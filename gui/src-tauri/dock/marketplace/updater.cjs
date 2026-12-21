'use strict';
// Only the installed native host invokes this helper. The page cannot supply
// a URL, executable, destination, repository or credentials.
const fs=require('node:fs/promises'), path=require('node:path'), crypto=require('node:crypto');
const {Readable,Transform}=require('node:stream');
const {pipeline}=require('node:stream/promises');
const {valid,products,readFeed,releases,asset}=require('./feed.cjs');
const cmp=(a,b)=>a.localeCompare(b,'en',{numeric:true});
function reject(code){throw Object.assign(new Error(code),{reason:code})}
const allowed=new Set(['github.com','release-assets.githubusercontent.com','objects.githubusercontent.com']);
async function request(address){
  const signal=AbortSignal.timeout(120000);
  for(let n=0;n<4;n++){
    const u=new URL(address);
    if(u.protocol!=='https:'||u.port||u.username||u.password||!allowed.has(u.hostname))reject('source');
    const r=await fetch(u,{signal,redirect:'manual',headers:{'User-Agent':'Critical-Backgrounds-Updater','Accept':'application/octet-stream'}});
    if(r.status===200)return r;
    await r.body?.cancel();
    if([301,302,303,307,308].includes(r.status)&&r.headers.has('location')){
      address=new URL(r.headers.get('location'),u);continue;
    }
    reject(r.status===404?'missing':[403,429].includes(r.status)?'limit':'offline');
  }
  reject('source');
}
function select(releases,current,channel,product='drift'){
  if(!Array.isArray(releases)||!valid(current)||!['stable','beta'].includes(channel))reject('source');
  const versions=releases.filter(r=>r.draft===false&&typeof r.prerelease==='boolean'&&
    (!r.prerelease||channel==='beta')&&typeof r.tag_name==='string'&&r.tag_name.startsWith('v')&&valid(r.tag_name.slice(1)))
    .map(r=>({...r,version:r.tag_name.slice(1)})).sort((a,b)=>cmp(b.version,a.version));
  if(!versions.length)return {state:'empty'};
  const r=versions[0],version=r.version;
  if(cmp(version,current)<=0)return {state:'current'};
  const name=asset(product,version);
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
async function run({action,channel,current,expected,expectedDigest,config=require('./release-source.json'),get=request,folder,read=readFeed,product='drift'}){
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
  const dir=folder||path.join(process.env.LOCALAPPDATA,'CEC Drift Data','Updates');
  const signed=await read({product,folder:dir,viaCDN:config.viaCDN===true});
  const info=select(releases(signed),current,channel,product);
  if(info.state!=='available')return {...out,...info};
  if((action==='install'||action==='stage')&&expected!==info.version)reject('changed');
  if(expectedDigest&&expectedDigest!==info.digest)reject('changed');
  const file=path.join(dir,info.name);
  const ready=await matches(file,info);
  if(action==='install'&&!ready)reject('integrity');
  if(!ready&&action==='check')return {...out,...info};
  if(!ready){
    await fs.mkdir(dir,{recursive:true});
    const tmp=file+'.'+crypto.randomUUID()+'.part';
    let count=0;
    try{
      const r=await get('https://github.com/'+repository+'/releases/download/v'+info.version+'/'+info.name);
      await pipeline(Readable.fromWeb(r.body),new Transform({transform(chunk,enc,done){
        count+=chunk.length;
        if(count>info.size)return done(Object.assign(new Error(),{reason:'integrity'}));
        done(null,chunk);
      }}),require('node:fs').createWriteStream(tmp,{flags:'wx'}));
      if(!await matches(tmp,info))reject('integrity');
      await fs.rename(tmp,file);
    }finally{await fs.rm(tmp,{force:true})}
  }
  return {...out,...info,state:action==='install'?'verified':'staged'};
}
// A first installation has no local version. Pin both the version and digest
// across all reads. CriticalRGB uses its own pinned GitHub release adapter,
// never the legacy RGB mirror. There is no fallback on verification failure.
async function prepare(product,folder,report,{read,get}={}){
  if(!Object.hasOwn(products,product)||!folder)reject('source');
  const opts={product,folder,channel:'stable',current:'0.0.0',config:products[product],read,get};
  const update=product==='criticalrgb'?require('./rgb-updater.cjs').run:run;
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
if(require.main===module&&process.argv[2]==='marketplace'){
  const product=process.argv[3];
  const report=line=>process.stdout.write(line+'\n');
  prepare(product,path.join(process.env.LOCALAPPDATA,'CEC Workspace','Packages'),report)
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
