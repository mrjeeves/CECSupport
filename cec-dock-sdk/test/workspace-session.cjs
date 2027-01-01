'use strict';
// Build two disposable, independently pinned connectors with an ephemeral
// test signer. No real registry, release signature or installed application.
const cp=require('node:child_process'), fs=require('node:fs'),c=require('node:crypto'),p=require('node:path'),a=require('node:assert/strict');
const sdk=p.resolve(__dirname,'..'),base=fs.mkdtempSync(p.join(sdk,'work/session-test-'));
const {publicKey,privateKey}=c.generateKeyPairSync('ec',{namedCurve:'prime256v1'});
const xy=publicKey.export({format:'der',type:'spki'}).subarray(-64).toString('hex');
const read=file=>fs.readFileSync(p.join(sdk,file),'utf8');
const write=(file,source)=>fs.writeFileSync(p.join(base,file),source);
const run=(exe,args,cwd=base)=>cp.execFileSync(exe,args,{cwd,windowsHide:true,stdio:'pipe'});
const production=Buffer.from(require('../marketplace/feed.cjs').publicXY,'base64').toString('hex');
a(read('Connector.cpp').includes(production));
write('Connector.cpp',read('Connector.cpp').replace(production,xy));
write('fixture.cpp',read('test/workspace-guard.cpp').replace('../Connector.cpp','Connector.cpp'));
write('image.cpp','#include <windows.h>\nextern "C" __declspec(dllexport) int WINAPI CecDockFooterHeightAtDpi(UINT){return 38;}\nextern "C" __declspec(dllexport) int testGeneration(){return GEN;}\n');
write('CMakeLists.txt',[
 'cmake_minimum_required(VERSION 3.20)','project(CecVersionTest LANGUAGES CXX)','set(CMAKE_CXX_STANDARD 17)',
 'add_compile_definitions(UNICODE _UNICODE _WIN32_WINNT=0x0A00)',
 'foreach(i 2 3)','add_library(image\${i} SHARED image.cpp)','target_compile_definitions(image\${i} PRIVATE GEN=\${i})',
 'add_executable(probe\${i} fixture.cpp)','target_include_directories(probe\${i} PRIVATE build/pin\${i})','endforeach()'
].join('\n').replaceAll('\\$','$'));
const cm=args=>run('cmake',args);
cm(['-S','.','-B','build','-G','Visual Studio 17 2022','-A','x64']);
const build=targets=>cm(['--build','build','--config','Release','--target',...targets]);
build(['image2','image3']);
const records={},files={};
for(const gen of [2,3]){
 const image=fs.readFileSync(p.join(base,'build/Release/image'+gen+'.dll'));
 const sha=c.createHash('sha256').update(image).digest('hex'),dock='Dock-'+sha.slice(0,24);
 const dir=p.join(base,'CEC Shared',dock);
 fs.mkdirSync(dir,{recursive:true});files[gen]=p.join(dir,'CECWorkspace.dll');fs.writeFileSync(files[gen],image);
 const doc=Buffer.from(JSON.stringify({format:'cec-updates-v1',kind:'workspace',abi:1,generation:gen,sha256:sha}));
 const sig=c.sign('sha256',doc,{key:privateKey,dsaEncoding:'ieee-p1363'});
 records[gen]='v1.0000000'+gen+'.'+sha+'.'+sig.toString('hex');
 fs.mkdirSync(p.join(base,'build/pin'+gen));
 write('build/pin'+gen+'/WorkspacePin.h','#define WORKSPACE_GENERATION '+gen+'u\n#define WORKSPACE_HASH "'+sha+'"\n#define WORKSPACE_COMPONENT L"'+dock+'"\n');
}
build(['probe2','probe3']);
function probe(gen,mode,record,peer,expect){
 const cwd=fs.mkdtempSync(p.join(base,'app-')),exe=p.join(cwd,'probe.exe');
 fs.copyFileSync(p.join(base,'build/Release/probe'+gen+'.exe'),exe);
 const args=[mode,record,peer,expect].filter(Boolean);
 if(mode==='hold')return {child:cp.spawn(exe,args,{cwd,windowsHide:true}),cwd};
 run(exe,args,cwd);
}
const old=records[2],fresh=records[3];
(async()=>{
 const {child,cwd}=probe(2,'hold',old);
 try{
  for(let i=0;!fs.existsSync(p.join(cwd,'mapped'));i++){a(i<250&&child.exitCode===null);await new Promise(r=>setTimeout(r,20))}
  probe(3,'current',fresh,old,old);probe(2,'current',old,fresh,old);
  probe(3,'legacy-companions',fresh,old,old);
  console.log('PASS optional navigation calls fail safely on the active older workspace');
  console.log('PASS running session stays unified through upgrade in both directions');
 }finally{fs.writeFileSync(p.join(cwd,'finish'),'');if(child.exitCode===null)await new Promise(r=>child.once('exit',r))}
 a.equal(child.exitCode,0);
 probe(2,'current',old,fresh,fresh);probe(3,'current',fresh,old,fresh);
 console.log('PASS fresh session and older app pick newest signed compatible installed image');
 probe(2,'blocked',old,fresh.replace('00000003','00000004'));
 fs.appendFileSync(files[3],'corrupt');probe(2,'blocked',old,fresh);
 fs.renameSync(files[3],files[3]+'.bad');probe(2,'blocked',old,fresh);
 probe(2,'current',old);
 console.log('PASS changed receipt, altered and missing newest image rejected, proper rollback restores previous');
})().catch(e=>{console.error(e);process.exitCode=1});
