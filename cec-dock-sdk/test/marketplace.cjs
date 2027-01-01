'use strict';
// Exercise both real Updaters with private files, no sockets or Windows Setup.
const test=require('node:test'),assert=require('node:assert/strict');
const fs=require('node:fs/promises'),path=require('node:path'),crypto=require('node:crypto');
const {products,readFeed,lifetime,asset,setupAsset,verify}=require('../marketplace/feed.cjs');
const {prepare}=require('../marketplace/updater.cjs');
const {privateKey,publicKey:trust}=crypto.generateKeyPairSync('ec',{namedCurve:'prime256v1'});
const now=1700000000,bytes=Buffer.from('test payload only');
const digest=crypto.createHash('sha256').update(bytes).digest('hex');
async function fixture(t,key,setup=false){
  const folder=await fs.mkdtemp(path.resolve(__dirname,'../work/market-test-'));
  t.after(()=>fs.rm(folder,{recursive:true,force:true}));
  const p=products[key],version='0.5.12',name=(setup?setupAsset:asset)(key,version);
  const state={payload:bytes,reads:0,downloads:0,bad:false,events:[]};
  function metadata(){
    state.reads++;
    return {version,name,size:bytes.length,digest:state.change===state.reads?'0'.repeat(64):digest};
  }
  const read=async options=>{
    assert.equal(options.setup,setup);
    assert.equal(options.product,key);
    const manifest={format:'cec-updates-v1',product:key,ownerId:p.ownerId,repository:p.repository,repositoryId:p.repositoryId,
      issued:now+state.reads,expires:now+state.reads+lifetime,stable:metadata(),beta:null};
    if(['criticalsound','criticalvideo','readycheck','criticalstudio'].includes(key)){manifest.alpha=manifest.stable;manifest.stable=null}
    if(setup){manifest.kind='setup';manifest.alpha??=null}
    const signature=crypto.sign('sha256',Buffer.from(JSON.stringify(manifest)),{key:privateKey,dsaEncoding:'ieee-p1363'}).toString('base64');
    if(state.bad)(manifest.alpha||manifest.stable).name='untrusted.msi';
    if(setup)assert.throws(()=>verify({manifest,signature},key,now,trust),/source/);
    return readFeed({...options,load:async url=>{
      assert.ok(url.endsWith('/'+key+(setup?'-setup':'')+'.json'));
      return {manifest,signature};
    },trust,now});
  };
  const get=async(url,download)=>{
    assert.notEqual(new URL(url).hostname,'api.github.com');
    assert.equal(url,'https://github.com/'+p.repository+'/releases/download/v'+version+'/'+name);
    if(key==='criticalrgb'&&!setup)assert.equal(download,true);
    state.downloads++;return new Response(state.payload);
  };
  state.run=()=>prepare(key,folder,event=>state.events.push(event),{read,get,setup});
  state.file=path.join(folder,name);
  return state;
}
for(const key of Object.keys(products)){
  test(key+' / signed setup stays separate from MSI updates',async t=>{
    const f=await fixture(t,key,true);
    const result=await f.run();
    assert.equal(result.state,'verified');assert.equal(result.name,setupAsset(key,'0.5.12'));
    assert.deepEqual(f.events,['downloading','verifying']);assert.equal(f.reads,3);
    f.bad=true;await assert.rejects(f.run(),/source/);
    const prior=await fixture(t,key,true);prior.change=3;await assert.rejects(prior.run(),/changed/);
    const wrong=await fixture(t,key,true);wrong.payload=Buffer.alloc(bytes.length);await assert.rejects(wrong.run(),/integrity/);
  });
  test(key+' / '+(['criticalsound','criticalvideo','readycheck','criticalstudio'].includes(key)?'alpha':'stable')+', staged, verified, cached',async t=>{
    const f=await fixture(t,key);
    assert.equal((await f.run()).state,'verified');
    assert.equal(f.reads,3);assert.deepEqual(f.events,['downloading','verifying']);
    assert.deepEqual(await fs.readFile(f.file),bytes);
    f.events=[];assert.equal((await f.run()).state,'verified');
    assert.deepEqual(f.events,['verifying']);assert.equal(f.downloads,1);
  });
  test(key+' / rejects invalid source and corrupt installer',async t=>{
    const f=await fixture(t,key);
    f.bad=true;await assert.rejects(f.run(),/source/);assert.equal(f.downloads,0);
    f.bad=false;f.payload=Buffer.alloc(bytes.length);
    await assert.rejects(f.run(),/integrity/);await assert.rejects(fs.stat(f.file),{code:'ENOENT'});
  });
  for(const change of [2,3])test(key+' / changed digest on read '+change,async t=>{
    const f=await fixture(t,key);f.change=change;
    await assert.rejects(f.run(),/changed/);assert.equal(f.downloads,change-2);
  });
}
test('Alpha cannot be offered as stable or beta',()=>{
  const {select}=require('../marketplace/updater.cjs');
  for(const key of ['criticalsound','criticalvideo','readycheck','criticalstudio']) for(const ch of ['stable','beta'])assert.throws(()=>select([],'0.0.0',ch,key),/source/);
  for(const key of ['drift','criticalrgb'])assert.throws(()=>select([],'0.0.0','alpha',key),/source/);
});
test('unknown products never reach an updater',async()=>{
  for(const key of ['__proto__','constructor','fake','../drift'])
    await assert.rejects(prepare(key,'unused',()=>assert.fail()),/source/);
});
