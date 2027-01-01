'use strict';
// The default suite is offline. --upstream only reads public release metadata.
const assert = require('node:assert/strict');
const {execFileSync} = require('node:child_process');
const fs = require('node:fs');
const path = require('node:path');
const {hosts,checkRegistry,verifySource,auditRelease} = require('../workspace-hosts.cjs');
const pack = require('../package-shared.cjs');
const {products} = require('../marketplace/feed.cjs');
const flags=process.argv.slice(2);
const api=endpoint=>JSON.parse(execFileSync('gh',['api','--hostname','github.com', endpoint],
  {windowsHide:true, encoding:'utf8',timeout:30000,maxBuffer:4*1024*1024}));
const read=p=>JSON.parse(fs.readFileSync(p,'utf8'));
const results=[];
for(const [key,h] of Object.entries(hosts)) {
  assert.throws(()=>checkRegistry({...products,collision:{dock:h.id}}),/Duplicate/);
  assert.throws(()=>checkRegistry({...products,collision:{dock:99,repositoryId:h.repositoryId}}),/already/);
  assert.throws(()=>pack.stage({product:key}),/Unknown CDS product/);
  const repo={full_name:h.repository,id:h.repositoryId,owner:{id:h.ownerId}};
  const release={draft:false,prerelease:false,tag_name:'v1.2.3',assets:[
    h.productName.replaceAll(' ', '.')+'_1.2.3_x64-setup.exe',h.binary+'-windows-x86_64.zip',
    h.binary+'-windows-x86_64.zip.sha256'
  ].map(name=>({name,state:'uploaded',size:10,digest:'sha256:'+'0'.repeat(64)}))};
  assert.equal(auditRelease(key,repo,release).signaturePresent,false);
  assert.throws(()=>auditRelease(key,{...repo,owner:{id:1}},release));
  assert.throws(()=>auditRelease(key,{...repo,id:1},release));
  assert.throws(()=>auditRelease(key,repo,{...release,draft:true}));
  assert.throws(()=>auditRelease(key,repo,{...release,assets:release.assets.slice(0,2)}));
  assert.throws(()=>auditRelease(key,repo,{...release,assets:[...release.assets,release.assets[0]]}));
  assert.throws(()=>auditRelease(key,repo,{...release,tag_name:'v9.9.9'}));
  release.assets.push({...release.assets[1],name:release.assets[1].name+'.minisig'});
  assert.equal(auditRelease(key,repo,release).signaturePresent,true);
  const row={key,id:h.id,repository:h.repository};
  if(flags.includes('--sources')){
    const [ams,support,dll]=flags.slice(flags.indexOf('--sources')+1);
    assert(ams&&support&&dll,'--sources <ams> <support> <workspace DLL>');
    row.binding=verifySource(key,key==='support'?support:ams,dll);
    assert.throws(()=>verifySource(key,key==='support'?ams:support,dll));
  }
  if(flags.includes('--proof')){
    assert(row.binding,'--proof needs --sources');
    const dir=path.resolve(flags[flags.indexOf('--proof')+1],key==='support'?'support':'ams');
    const m=read(path.join(dir,'manifest.json'));
    assert.equal(m.id,h.id);
    assert.equal(m.product,key);
    assert(m.workspaceOnly===true&&m.proofOnly===true);
    assert.deepEqual(Object.keys(m.shared).sort(),['components','dock','files']);
    assert.equal(m.shared.dock,row.binding.dock);
    assert.deepEqual(Object.keys(m.shared.components),[m.shared.dock]);
    assert.deepEqual(m.shared.files,{[path.join(m.shared.dock,'CECWorkspace.dll')]:row.binding.hash});
    const target=path.join(dir,'image');
    pack.checkImage(m,target,path.join(target,key==='support'?'support':'ams'),'');
    row.proof='connector only';
  }
  if(flags.includes('--upstream')){
    const base='repos/'+h.repository;
    row.upstream=auditRelease(key,api(base),api(base+'/releases/latest'));
  }
  results.push(row);
}
console.log(JSON.stringify(results,null,2));
