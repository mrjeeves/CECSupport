'use strict';
// This verifier is shared by the CEC publisher and the Windows update helper.
// Only public material belongs here. No installer URLs are accepted from a feed.
const crypto=require('node:crypto');
const fs=require('node:fs/promises'),path=require('node:path');
const owner='criticalerrorcomputing-cloud',ownerId=225439076;
const products={
  drift:{repository:owner+'/CEC-Drift',repositoryId:1503726109,ownerId,prefix:'CECDrift',
    about:'Choose a different live wallpaper for each display. Pause playback during games or when a window covers the screen.',
    dock:2,title:'Critical Backgrounds',detail:'Live wallpapers for each display',exe:'CEC Drift.exe',
    upgrade:'442A3884-211D-4D06-9EA2-86828ACB8BCE'},
  criticalrgb:{repository:owner+'/CriticalRGB',repositoryId:1502722599,ownerId,prefix:'CriticalRGB',
    about:'Build a 3D preview of your PC, map lights to devices and try lighting effects before saving a profile.',
    dock:1,title:'CriticalRGB',detail:'Lighting for your RGB devices',exe:'CriticalRGB.exe',
    upgrade:'3F83FCDC-42A1-410B-BA77-23D895CF7C2B'}
};
const publicXY='VQgnC1YwPMd0NJwDULqcA2aEgfkPuaqx8XcWjN+Ofom9QRADr2uNsJjtnckJgIa0mlFRPjT1FfaniRVuFVjWYw==';
const raw=Buffer.from(publicXY,'base64');
const key=crypto.createPublicKey({format:'jwk',key:{kty:'EC',crv:'P-256',
  x:raw.subarray(0,32).toString('base64url'),y:raw.subarray(32).toString('base64url')}});
const lifetime=365*86400;
function reject(reason='source'){throw Object.assign(new Error(reason),{reason})}
const valid=v=>typeof v==='string'&&/^(0|[1-9]\d{0,2})\.(0|[1-9]\d{0,2})\.(0|[1-9]\d{0,4})$/.test(v)
  && v.split('.').every((x,i)=>Number(x)<(i===2?65536:256));
function asset(product,version){return products[product].prefix+'-'+version+'-win-x64.msi'}
function verify(doc,product,now=Math.floor(Date.now()/1000),trust=key){
  const p=products[product],m=doc?.manifest;
  if(!p||!m||typeof doc.signature!=='string'||!/^[A-Za-z0-9+/]{86}==$/.test(doc.signature)||
    !crypto.verify('sha256',Buffer.from(JSON.stringify(m)),{key:trust,dsaEncoding:'ieee-p1363'},Buffer.from(doc.signature,'base64')))reject();
  if(m.format!=='cec-updates-v1'||m.product!==product||m.repository!==p.repository||
     m.repositoryId!==p.repositoryId||m.ownerId!==p.ownerId||!Number.isSafeInteger(m.issued)||
     m.issued>now+300||m.expires!==m.issued+lifetime||m.expires<=now)reject();
  for(const channel of ['stable','beta']){
    const entry=m[channel];
    if(entry===null)continue;
    if(!entry||!valid(entry.version)||entry.name!==asset(product,entry.version)||
       !Number.isSafeInteger(entry.size)||entry.size<=0||entry.size>268435456||
       typeof entry.digest!=='string'||!/^[a-f0-9]{64}$/.test(entry.digest))reject();
  }
  return m;
}
function releases(m){
  return ['stable','beta'].flatMap(c=>m[c]?[{draft:false,prerelease:c==='beta',tag_name:'v'+m[c].version,
    assets:[{name:m[c].name,size:m[c].size,digest:'sha256:'+m[c].digest,state:'uploaded'}]}]:[]);
}
const origin='https://updates.criticalerrorcomputing.com/';
const mirror='https://raw.githubusercontent.com/'+owner+'/CEC-Updates/main/public/';
async function fetchDocument(url){
  let response;
  try{
    response=await fetch(url,{redirect:'error',signal:AbortSignal.timeout(9000),headers:{'User-Agent':'CEC-Updates/1'}});
  }catch{reject('offline')}
  if(!response.ok){await response.body?.cancel();reject('offline')}
  if(!response.body||Number(response.headers.get('content-length'))>16384){await response.body?.cancel();reject()}
  const chunks=[];let size=0;
  for await(const part of response.body){size+=part.length;if(size>16384)reject();chunks.push(part)}
  try{return JSON.parse(Buffer.concat(chunks).toString('utf8'))}catch{reject()}
}
async function readFeed({product,folder,viaCDN=false,load=fetchDocument,trust=key,now=Math.floor(Date.now()/1000)}){
  if(!Object.hasOwn(products,product))reject();
  const name=product+'.json';
  let doc;
  if(viaCDN){
    try{doc=await load(origin+name)}
    catch(e){if(e.reason!=='offline')throw e;doc=await load(mirror+name)}
  }else doc=await load(mirror+name);
  const m=verify(doc,product,now,trust);
  // A signed older response must not replace an update the client has already seen.
  const record=path.join(folder,product+'-last-feed.json');
  let previous;
  try{previous=JSON.parse(await fs.readFile(record,'utf8'))}
  catch(e){if(e.code!=='ENOENT')reject()}
  if(previous){
    const prior=verify(previous,product,Math.min(now,previous.manifest?.issued||now),trust);
    if(m.issued<prior.issued||m.issued===prior.issued&&JSON.stringify(m)!==JSON.stringify(prior))reject();
    if(m.issued===prior.issued)return m;
  }
  await fs.mkdir(folder,{recursive:true});
  const tmp=record+'.'+crypto.randomUUID()+'.part';
  try{
    await fs.writeFile(tmp,JSON.stringify(doc),{flag:'wx'});
    await fs.rename(tmp,record);
  }finally{await fs.rm(tmp,{force:true})}
  return m;
}
module.exports={products,valid,asset,publicXY,verify,releases,readFeed,lifetime,mirror,origin,fetchDocument};
