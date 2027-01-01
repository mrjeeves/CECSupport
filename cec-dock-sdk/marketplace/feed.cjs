'use strict';
// This verifier is shared by the CEC publisher and the Windows update helper.
// Only public material belongs here. No installer URLs are accepted from a feed.
const crypto=require('node:crypto');
const fs=require('node:fs/promises'),path=require('node:path');
const owner='criticalerrorcomputing-cloud',ownerId=225439076;
const isAlpha=product=>['criticalsound','criticalvideo','readycheck','criticalstudio'].includes(product);
const products={
  criticalstudio:{"repository":"criticalerrorcomputing-cloud/CriticalStudio","repositoryId":1509015547,"ownerId":225439076,"prefix":"CriticalStudio","about":"Compose scenes and record landscape and portrait MP4s together. Destination tests are local. Live broadcasting is unavailable.","dock":8,"title":"Critical Studio","detail":"Scene mixing and dual-layout recording","exe":"CriticalStudio.exe","upgrade":"DD4256CE-B8AD-4E1D-99FC-BE44891A4B18"},
  criticalvideo:{repository:owner+'/CriticalVideo',repositoryId:1506312269,ownerId,prefix:'CriticalVideo',
    about:'Plan display layouts and preview video routing across screens. Alpha features are experimental.',
    dock:6,title:'Critical Video',detail:'Video routing and display layouts',exe:'CriticalVideo.exe',
    upgrade:'E58A79A4-F443-4CFD-8B6A-BFDB5A6006D2'},
  readycheck:{repository:owner+'/CriticalReadyCheck',repositoryId:1506226880,ownerId,prefix:'CriticalReadyCheck',
    about:'Check storage, memory, display settings and Windows health before gaming. Review local findings and choose your next steps.',
    dock:7,title:'Critical ReadyCheck',detail:'Gaming PC readiness checks',exe:'CriticalReadyCheck.exe',
    upgrade:'941FE94E-BD1F-4CAA-A87D-36AF1858ACF8'},
  criticalsound:{repository:owner+'/CriticalSound',repositoryId:1506211492,ownerId,prefix:'CriticalSound',
    about:'Map Windows audio sessions, adjust volume and try mirroring an app to another output. Alpha features are experimental.',
    dock:5,title:'Critical Sound',detail:'Audio routing for Windows',exe:'CriticalSound.exe',
    upgrade:'EF7B44B7-97A5-48FF-BA10-86A82C767C8E'},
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
function setupAsset(product,version){return products[product].prefix+'-'+version+'-Setup-x64.exe'}
function verify(doc,product,now=Math.floor(Date.now()/1000),trust=key,setup=false){
  const p=products[product],m=doc?.manifest;
  if(!p||!m||typeof doc.signature!=='string'||!/^[A-Za-z0-9+/]{86}==$/.test(doc.signature)||
    !crypto.verify('sha256',Buffer.from(JSON.stringify(m)),{key:trust,dsaEncoding:'ieee-p1363'},Buffer.from(doc.signature,'base64')))reject();
  if(m.format!=='cec-updates-v1'||m.product!==product||m.repository!==p.repository||
     m.repositoryId!==p.repositoryId||m.ownerId!==p.ownerId||!Number.isSafeInteger(m.issued)||
     m.issued>now+300||m.expires!==m.issued+lifetime||m.expires<=now)reject();
  const alpha=isAlpha(product);
  if(setup && (m.kind!=='setup'||m.beta!==null||!(alpha?m.alpha:m.stable)||(!alpha&&m.alpha!==null)))reject();
  if(!setup&&m.kind!==undefined)reject();
  if(alpha&&(m.stable!==null||m.beta!==null||!m.alpha))reject();
  for(const channel of alpha?['alpha']:['stable','beta']){
    const entry=m[channel];
    if(entry===null)continue;
    if(!entry||!valid(entry.version)||entry.name!==(setup?setupAsset:asset)(product,entry.version)||
       !Number.isSafeInteger(entry.size)||entry.size<=0||entry.size>268435456||
       typeof entry.digest!=='string'||!/^[a-f0-9]{64}$/.test(entry.digest))reject();
  }
  return m;
}
function releases(m){
  if(isAlpha(m.product)){
    const a=m.alpha;
    return a?[{draft:false,prerelease:true,channel:'alpha',tag_name:'v'+a.version,
      assets:[{name:a.name,size:a.size,digest:'sha256:'+a.digest,state:'uploaded'}]}]:[];
  }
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
async function readFeed({product,folder,setup=false,viaCDN=false,load=fetchDocument,trust=key,now=Math.floor(Date.now()/1000)}){
  if(!Object.hasOwn(products,product))reject();
  const id=product+(setup?'-setup':'');
  const name=id+'.json';
  let doc;
  if(viaCDN){
    try{doc=await load(origin+name)}
    catch(e){if(e.reason!=='offline')throw e;doc=await load(mirror+name)}
  }else doc=await load(mirror+name);
  const m=verify(doc,product,now,trust,setup);
  // A signed older response must not replace an update the client has already seen.
  const record=path.join(folder,id+'-last-feed.json');
  let previous;
  try{previous=JSON.parse(await fs.readFile(record,'utf8'))}
  catch(e){if(e.code!=='ENOENT')reject()}
  if(previous){
    const prior=verify(previous,product,Math.min(now,previous.manifest?.issued||now),trust,setup);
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
module.exports={setupAsset,products,isAlpha,valid,asset,publicXY,verify,releases,readFeed,lifetime,mirror,origin,fetchDocument};
