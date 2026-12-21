'use strict';
// Only the installed native host invokes this helper. The page cannot supply
// a URL, executable, destination, repository or credentials.
const fs=require('node:fs/promises'), path=require('node:path'), crypto=require('node:crypto');
const {Readable,Transform}=require('node:stream');
const {pipeline}=require('node:stream/promises');
const versionPattern=/^(0|[1-9]\d{0,2})\.(0|[1-9]\d{0,2})\.(0|[1-9]\d{0,4})$/;
const valid=v=>typeof v==='string'&&versionPattern.test(v)&&v.split('.').every((part,i)=>Number(part)<(i===2?65536:256));
const cmp=(a,b)=>a.localeCompare(b,'en',{numeric:true});
function reject(code){throw Object.assign(new Error(code),{reason:code})}
const allowed=new Set(['api.github.com','github.com','release-assets.githubusercontent.com','objects.githubusercontent.com']);
async function request(address,asset=false){
  const signal=AbortSignal.timeout(asset?120000:15000);
  for(let n=0;n<4;n++){
    const u=new URL(address);
    if(u.protocol!=='https:'||u.port||u.username||u.password||!allowed.has(u.hostname)||(!asset&&u.hostname!=='api.github.com'))reject('source');
    const r=await fetch(u,{signal,redirect:'manual',headers:{'User-Agent':'CEC-CriticalRGB-Updater','Accept':asset?'application/octet-stream':'application/vnd.github+json'}});
    if(r.status===200)return r;
    await r.body?.cancel();
    if(asset&&[301,302,303,307,308].includes(r.status)&&r.headers.has('location')){
      address=new URL(r.headers.get('location'),u);continue;
    }
    reject(r.status===404?'missing':[403,429].includes(r.status)?'limit':'offline');
  }
  reject('source');
}
function select(releases,current,channel){
  if(!Array.isArray(releases)||!valid(current)||!['stable','beta'].includes(channel))reject('source');
  const versions=releases.filter(r=>r.draft===false&&typeof r.prerelease==='boolean'&&
    (!r.prerelease||channel==='beta')&&typeof r.tag_name==='string'&&r.tag_name.startsWith('v')&&valid(r.tag_name.slice(1)))
    .map(r=>({...r,version:r.tag_name.slice(1)})).sort((a,b)=>cmp(b.version,a.version));
  if(!versions.length)return {state:'empty'};
  const r=versions[0],version=r.version;
  if(cmp(version,current)<=0)return {state:'current'};
  const name='CriticalRGB-'+version+'-win-x64.msi';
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
async function run({action,channel,current,expected,expectedDigest,config=require('./release-source.json'),get=request,folder}){
  const {repository,repositoryId,ownerId}=config;
  const out={repository,current,channel};
  const pinned=Number.isSafeInteger(repositoryId)&&repositoryId>0&&Number.isSafeInteger(ownerId)&&ownerId>0&&
      repository==='criticalerrorcomputing-cloud/CriticalRGB';
  if(!pinned)return {...out,state:'unconfigured'};
  if(action==='status')return {...out,state:'idle'};
  if(!['check','stage','auto','install'].includes(action))reject('source');
  const api='https://api.github.com/repos/'+repository;
  const repo=await (await get(api)).json();
  if(repo.id!==repositoryId||repo.owner?.id!==ownerId||repo.full_name?.toLowerCase()!==repository.toLowerCase()||
      repo.private!==false||repo.archived!==false)reject('source');
  const info=select(await (await get(api+'/releases?per_page=100')).json(),current,channel);
  if(info.state!=='available')return {...out,...info};
  if((action==='install'||action==='stage')&&expected!==info.version)reject('changed');
  if(expectedDigest&&expectedDigest!==info.digest)reject('changed');
  const dir=folder||path.join(process.env.LOCALAPPDATA,'CEC RGB','Updates');
  const file=path.join(dir,info.name);
  const ready=await matches(file,info);
  if(action==='install'&&!ready)reject('integrity');
  if(!ready&&action==='check')return {...out,...info};
  if(!ready){
    await fs.mkdir(dir,{recursive:true});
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
      await fs.rename(tmp,file);
    }finally{await fs.rm(tmp,{force:true})}
  }
  return {...out,...info,state:action==='install'?'verified':'staged'};
}
if(require.main===module){
  const source=require('./release-source.json');
  const [action,channel,current,expected]=process.argv.slice(2);
  run({action,channel,current,expected}).catch(e=>({current,repository:source.repository,channel,state:e.reason||'offline'}))
    .then(data=>process.stdout.write(JSON.stringify(data)));
}
module.exports={select,run};
