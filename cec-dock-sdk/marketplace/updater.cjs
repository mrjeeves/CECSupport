'use strict';
// Only the installed native host invokes this helper. The page cannot supply
// a URL, executable, destination, repository or credentials.
const fs=require('node:fs/promises'), path=require('node:path'), crypto=require('node:crypto');
const {Readable,Transform}=require('node:stream');
const {pipeline}=require('node:stream/promises');
const {setTimeout:wait}=require('node:timers/promises');
const {valid,products,isAlpha,readFeed,releases,asset,setupAsset}=require('./feed.cjs');
const cmp=(a,b)=>a.localeCompare(b,'en',{numeric:true});
function reject(code){throw Object.assign(new Error(code),{reason:code})}
const allowed=new Set(['github.com','release-assets.githubusercontent.com','objects.githubusercontent.com']);
async function request(address){
  const signal=AbortSignal.timeout(120000);
  for(let n=0;n<4;n++){
    const u=new URL(address);
    if(u.protocol!=='https:'||u.port||u.username||u.password||!allowed.has(u.hostname))reject('source');
    const r=await fetch(u,{signal,redirect:'manual',headers:{'User-Agent':'CEC-Desktop-Updater',
      'Accept':'application/octet-stream'}});
    if(r.status===200)return r;
    await r.body?.cancel();
    if([301,302,303,307,308].includes(r.status)&&r.headers.has('location')){
      address=new URL(r.headers.get('location'),u);continue;
    }
    reject(r.status===404?'missing':[403,429].includes(r.status)?'limit':'offline');
  }
  reject('source');
}
function select(releases,current,channel,product='drift',setup=false){
  const alpha=isAlpha(product);
  if(!Array.isArray(releases)||!valid(current)||!(alpha?['alpha']:['stable','beta']).includes(channel))reject('source');
  const versions=releases.filter(r=>r.draft===false&&typeof r.prerelease==='boolean'&&
    (alpha?r.prerelease&&r.channel==='alpha':!r.prerelease||channel==='beta')&&typeof r.tag_name==='string'&&r.tag_name.startsWith('v')&&valid(r.tag_name.slice(1)))
    .map(r=>({...r,version:r.tag_name.slice(1)})).sort((a,b)=>cmp(b.version,a.version));
  if(!versions.length)return {state:'empty'};
  const r=versions[0],version=r.version;
  if(cmp(version,current)<=0)return {state:'current'};
  const name=(setup?setupAsset:asset)(product,version);
  const a=r.assets?.find(item=>item.name===name&&item.state==='uploaded');
  if(!a||!Number.isSafeInteger(a.size)||a.size<=0||a.size>256*1024*1024||
     !/^sha256:[a-f0-9]{64}$/.test(a.digest))reject('integrity');
  return {state:'available',version,name,digest:a.digest.slice(7),size:a.size,preview:r.prerelease};
}
async function matches(file,info){
  try{
    if((await fs.lstat(file)).size!==info.size||!(await fs.lstat(file)).isFile())return false;
    const hash=crypto.createHash('sha256');
    for await(const data of require('node:fs').createReadStream(file))hash.update(data);
    return hash.digest('hex')===info.digest;
  }catch(e){if(e.code==='ENOENT')return false;throw e}
}
// Separate app processes can stage the same drawer package. Only the writer
// downloads. Waiters must still verify the exact signed size and digest.
async function stageOnce(file,info,write){
  const claim=file+'.staging';
  const token=crypto.randomUUID();
  const pending=claim+'.'+token;
  let owned=pending;
  const start=performance.now();
  let interval=25,heartbeat;
  // A nonempty directory cannot be replaced by a second rename. The unique
  // child prevents a late cleanup from removing the next writer's lease.
  await fs.mkdir(path.join(pending,token),{recursive:true});
  try{
    for(;;){
      if(performance.now()-start>155000)reject('offline');
      try{
        await fs.rename(pending,claim);
        owned=claim;
        break;
      }catch(e){
        if(!['EEXIST','EPERM','EACCES','ENOTEMPTY','EBUSY'].includes(e.code))throw e;
      }
      if(await matches(file,info))return;
      try{
        const holder=await fs.lstat(claim);
        if(!holder.isDirectory())reject('integrity');
        const entries=await fs.readdir(claim);
        if(entries.length===0)await fs.rmdir(claim);
        else if(entries.length===1&&/^[a-f0-9-]{36}$/.test(entries[0])){
          const marker=path.join(claim,entries[0]);
          if(Date.now()-(await fs.lstat(marker)).mtimeMs>12000){
            await fs.rmdir(marker);
            await fs.rmdir(claim);
          }
        }else reject('integrity');
      }catch(e){if(!['ENOENT','ENOTEMPTY','EBUSY','EPERM'].includes(e.code))throw e}
      await wait(interval);
      interval=Math.min(350,interval*2);
    }
    const marker=path.join(claim,token);
    heartbeat=setInterval(()=>{
      const now=new Date();
      fs.utimes(marker,now,now).catch(()=>{});
    },2000);
    heartbeat.unref();
    if(!await matches(file,info))await write();
  }finally{
    clearInterval(heartbeat);
    await fs.rmdir(path.join(owned,token)).catch(e=>{if(e.code!=='ENOENT')throw e});
    await fs.rmdir(owned).catch(e=>{if(!['ENOENT','ENOTEMPTY'].includes(e.code))throw e});
  }
}
async function run({action,channel,current,expected,expectedDigest,config=require('./release-source.json'),get=request,folder,read=readFeed,product='drift',setup=false}){
  if(!Object.hasOwn(products,product))reject('source');
  const p=products[product];
  const {repository,repositoryId,ownerId}=config;
  const out={repository,current,channel};
  const pinned=Number.isSafeInteger(repositoryId)&&repositoryId>0&&Number.isSafeInteger(ownerId)&&ownerId>0&&
      repository===p.repository;
  if(!pinned)return {...out,state:'unconfigured'};
  if(action==='status')return {...out,state:'idle'};
  if(!['check','stage','auto','install'].includes(action))reject('source');
  if(repositoryId!==p.repositoryId||ownerId!==p.ownerId||repository!==p.repository)reject('source');
  if(!valid(current)||!(isAlpha(product)?channel==='alpha':['stable','beta'].includes(channel)))reject('source');
  const dir=folder||path.join(process.env.LOCALAPPDATA,'CEC Drift Data','Updates');
  // The signed feed binds product, owner, repository, channel and payload on
  // every read. Public API quotas must not gate an already verified download.
  const candidates=releases(await read({product,setup,folder:dir,viaCDN:config.viaCDN===true}));
  const info=select(candidates,current,channel,product,setup);
  if(info.state!=='available')return {...out,...info};
  if((action==='install'||action==='stage')&&expected!==info.version)reject('changed');
  if(expectedDigest&&expectedDigest!==info.digest)reject('changed');
  const file=path.join(dir,info.name);
  const ready=await matches(file,info);
  if(action==='install'&&!ready)reject('integrity');
  if(!ready&&action==='check')return {...out,...info};
  if(!ready){
    await fs.mkdir(dir,{recursive:true});
    await stageOnce(file,info,async()=>{
      const tmp=file+'.'+crypto.randomUUID()+'.part';
      let count=0;
      try{
        const r=await get('https://github.com/'+repository+'/releases/download/v'+info.version+'/'+info.name,true);
        await pipeline(Readable.fromWeb(r.body),new Transform({transform(chunk,enc,done){
          count+=chunk.length;
          if(count>info.size)return done(Object.assign(new Error(),{reason:'integrity'}));
          done(null,chunk);
        }}),require('node:fs').createWriteStream(tmp,{flags:'wx'}));
        if(!await matches(tmp,info))reject('integrity');
        try{await fs.rename(tmp,file)}
        catch(e){
          // An older client can still finish first without taking a claim.
          if(!['EPERM','EACCES','EBUSY','EEXIST'].includes(e.code)||!await matches(file,info))throw e;
        }
      }finally{await fs.rm(tmp,{force:true})}
    });
  }
  return {...out,...info,state:action==='install'?'verified':'staged'};
}
// A first installation has no local version. Pin both the version and digest
// across all reads. There is no fallback on verification failure.
async function prepare(product,folder,report,{read,get,setup=false}={}){
  if(!Object.hasOwn(products,product)||!folder)reject('source');
  const opts={product,folder,setup,channel:isAlpha(product)?'alpha':'stable',current:'0.0.0',config:products[product],read,get};
  const update=run;
  const offer=await update({...opts,action:'check'});
  if(!['available','staged'].includes(offer.state))reject(offer.state);
  const pin={...opts,expected:offer.version,expectedDigest:offer.digest};
  if(offer.state==='available'){
    report('downloading');
    const staged=await update({...pin,action:'stage'});
    if(staged.state!=='staged')reject('changed');
  }
  report('verifying');
  const result=await update({...pin,action:'install'});
  if(result.state!=='verified')reject('integrity');
  return result;
}
if(require.main===module&&['marketplace','marketplace-setup'].includes(process.argv[2])){
  const product=process.argv[3];
  const report=line=>process.stdout.write(line+'\n');
  prepare(product,path.join(process.env.LOCALAPPDATA,'CEC Workspace','Packages'),report,{setup:process.argv[2]==='marketplace-setup'})
    .then(info=>report('verified '+info.name+' '+info.digest))
    .catch(e=>{report(e.reason||'offline');process.exitCode=1});
}else if(require.main===module){
  const source=require('./release-source.json');
  const [action,channel,current,expected,expectedDigest,format]=process.argv.slice(2);
  run({action,channel,current,expected:expected==='-'?undefined:expected,
       expectedDigest:expectedDigest==='-'?undefined:expectedDigest})
    .catch(e=>({current,repository:source.repository,channel,state:e.reason||'offline'}))
    .then(data=>process.stdout.write(format==='native'?
      [data.state,data.version||'-',data.digest||'-'].join(' '):JSON.stringify(data)));
}
module.exports={select,run,prepare};
