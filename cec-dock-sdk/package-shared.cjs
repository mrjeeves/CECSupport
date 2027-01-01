'use strict';
// Per-user WiX components. Identity and key paths must never depend on host name,
// build location or install order. New bytes get a new, side-by-side directory.
const fs=require('node:fs'),path=require('node:path'),crypto=require('node:crypto');
const assert=require('node:assert/strict');
const hash=data=>crypto.createHash('sha256').update(data).digest('hex');
const digest=file=>hash(fs.readFileSync(file));
// One official ABI-bound receipt, identical for every installer sharing this image.
// Verify against the update public key before writing the MSI component.
const workspaceRecord='v1.00000005.431f70f46ef23dc3249335b2e90e7d9868ba04a9aed66f29991827b40a745a02.ac0837814fc808429b9d5e7b20b014298929072050804a4b46f446221b3ee1f18dc4483660235ac2a34c50b1647e844a7bb95d67064335063e1f3e41809954aa';
function verifyRecord(sha,generation,record=workspaceRecord){
  assert.match(record,/^v1\.[0-9a-f]{8}\.[0-9a-f]{64}\.[0-9a-f]{128}$/);
  const [,rank,digest,signature]=record.split('.');
  assert.equal(sha,digest,'Unapproved workspace image');
  assert.equal(parseInt(rank,16),generation,'Workspace generation mismatch');
  const xy=Buffer.from('VQgnC1YwPMd0NJwDULqcA2aEgfkPuaqx8XcWjN+Ofom9QRADr2uNsJjtnckJgIa0mlFRPjT1FfaniRVuFVjWYw==','base64');
  const key=crypto.createPublicKey({format:'jwk',key:{kty:'EC',crv:'P-256',x:xy.subarray(0,32).toString('base64url'),y:xy.subarray(32).toString('base64url')}});
  const data=Buffer.from(JSON.stringify({format:'cec-updates-v1',kind:'workspace',abi:1,generation,sha256:sha}));
  assert(crypto.verify('sha256',data,{key,dsaEncoding:'ieee-p1363'},Buffer.from(signature,'hex')),'Invalid workspace receipt');
  return record;
}
function verifyConnector(bytes,sha){
  assert(bytes.includes(Buffer.from('CEC.Workspace.1.Image.Signed.','utf16le')),'Missing signed session selection');
  assert(bytes.includes(Buffer.from(sha)),'Launcher does not pin this workspace image');
  assert(bytes.includes(Buffer.from('Local\\CEC.Workspace.1.Image.','utf16le')),
    'Launcher lacks the shared workspace version guard');
}
const runtime='Node-24.18.0-x64';
const helpers=['feed.cjs','updater.cjs','update-client.cjs'];
const registered=new Set(['criticalrgb','drift','criticalsound','criticalvideo','readycheck','criticalstudio']);
function helperFiles(scripts){
  return Object.fromEntries(helpers.map(name=>[name,path.join(name==='update-client.cjs'?__dirname:scripts,name)]));
}
function identities(scripts){
  return Object.fromEntries(Object.entries(helperFiles(scripts)).map(([name,file])=>[name,digest(file)]));
}
function pin(product,updates){
  const config=['criticalrgb','drift'].includes(product)?",require('./release-source.json')":"";
  return "'use strict';\nconst client=require('../CEC Shared/"+updates+"/update-client.cjs').client('"+product+"'"+config+");\nmodule.exports=client;\nif(require.main===module)client.launch();\n";
}
function stage({product,work,app,binary,image,license,scripts,components,workspaceOnly=false}){
  if(workspaceOnly)assert(!registered.has(product),'Registered products require the shared CDS updater');
  else assert(registered.has(product),'Unknown CDS product');
  const shared={files:{},components:{}};
  let xml='<DirectoryRef Id="LocalAppDataFolder"><Directory Id="CecShared" Name="CEC Shared">';
  function component(dir,inputs,value=1){
    const key=hash('CEC/x64/perUser/v1/'+dir);
    const guid=[key.slice(0,8),key.slice(8,12),'4'+key.slice(13,16),'8'+key.slice(17,20),key.slice(20,32)].join('-').toUpperCase();
    const id='Shared'+key.slice(0,24);
    shared.components[dir]=guid;
    components.push('<ComponentRef Id="'+id+'"/>');
    xml+='<Directory Id="D'+id+'" Name="'+dir+'"><Component Id="'+id+'" Guid="'+guid+'" Win64="yes" Shared="yes">';
    xml+='<RegistryValue Root="HKCU" Key="Software\\Critical Error Computing\\Shared" Name="'+dir+'" Value="'+value+'" Type="'+(value===1?'integer':'string')+'" KeyPath="yes"/>';
    xml+='<RemoveFolder Id="R'+id+'" On="uninstall"/>';
    xml+='<RemoveFolder Id="P'+id+'" Directory="CecShared" On="uninstall"/>';
    fs.mkdirSync(path.join(work,'Shared',dir),{recursive:true});
    for(const [name,src] of Object.entries(inputs)){
      const relative=path.join(dir,name);
      fs.copyFileSync(src,path.join(work,'Shared',relative));
      shared.files[relative]=digest(src);
      xml+='<File Id="S'+hash(relative).slice(0,24)+'" Source="Shared\\'+relative+'"/>';
    }
    xml+='</Component></Directory>';
  }
  const sha=digest(image);
  verifyConnector(fs.readFileSync(binary),sha);
  shared.dock='Dock-'+sha.slice(0,24);
  const markers=[...fs.readFileSync(image).toString('latin1').matchAll(/CEC\.Workspace\.1\.Generation\.([1-9]\d*);\0/g)];
  assert.equal(markers.length,1,'Missing or ambiguous workspace generation');
  const generation=Number(markers[0][1]);
  assert(generation>1&&generation<=0x7fffffff,'Invalid workspace generation');
  component(shared.dock,{'CECWorkspace.dll':image},verifyRecord(sha,generation));
  // Visual-only hosts can participate without installing any updater or runtime.
  if(workspaceOnly)return {shared,xml:xml+'</Directory></DirectoryRef>'};
  shared.runtime=runtime;
  component(runtime,{'node.exe':process.execPath,'LICENSE.txt':license});
  shared.updates='Updates-'+hash(JSON.stringify(identities(scripts))).slice(0,24);
  component(shared.updates,helperFiles(scripts));
  fs.mkdirSync(app,{recursive:true});
  fs.writeFileSync(path.join(app,'updater.cjs'),pin(product,shared.updates));
  verify({shared,files:{'updater.cjs':digest(path.join(app,'updater.cjs'))}},product,scripts);
  return {shared,xml:xml+'</Directory></DirectoryRef>'};
}
function verify(manifest,product,scripts){
  assert(registered.has(product),'Unknown CDS product');
  const s=manifest.shared;
  assert(s&&s.runtime===runtime);
  assert.equal(s.files[path.join(runtime,'node.exe')],'9a4eb5f1c29c6a2e93852ead46b999e284a6a5ca8bab4d4e241d587d025a52de');
  assert.equal(s.files[path.join(runtime,'LICENSE.txt')],'148eacf7863ef4329224a29398623077200a27194aa075569faf4a0a85566ca5');
  assert.equal(s.dock,'Dock-'+s.files[path.join(s.dock,'CECWorkspace.dll')].slice(0,24));
  const ids=identities(scripts);
  assert.equal(s.updates,'Updates-'+hash(JSON.stringify(ids)).slice(0,24));
  for(const [name,sha] of Object.entries(ids))assert.equal(s.files[path.join(s.updates,name)],sha,name);
  assert.equal(manifest.files['updater.cjs'],hash(pin(product,s.updates)));
  for(const relative of Object.keys(manifest.files)){
    assert(!/(^|[\\/])(node\.exe|feed\.cjs|update-client\.cjs|rgb-updater\.cjs|marketplace[\\/])|[\\/]updater\.cjs$/i.test(relative),
      'Private CDS runtime or updater in '+relative);
  }
}
function checkImage(manifest,target,app,msi){
  const root=path.join(path.dirname(app),'CEC Shared');
  const expected=new Map();
  for(const [dir,files] of [[app,manifest.files],[root,manifest.shared.files]]){
    for(const [relative,sha] of Object.entries(files)){
      const file=path.resolve(dir,relative);
      assert(file.startsWith(dir+path.sep));
      assert.equal(digest(file),sha,relative);
      expected.set(file,sha);
    }
  }
  for(const f of fs.readdirSync(target,{recursive:true})){
    const file=path.join(target,f);
    if(fs.statSync(file).isFile()&&f!==msi)assert(expected.has(file),'Untracked file '+f);
  }
  return path.join(root,runtime,'node.exe');
}
module.exports={stage,verify,checkImage,verifyConnector,verifyRecord,workspaceRecord};


