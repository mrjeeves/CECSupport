'use strict';
// A generated app-local pin fixes the product and the exact shared engine.
// The host supplies only its channel, current version and accepted offer.
const path=require('node:path');
const {products,valid}=require('./feed.cjs');
const engine=require('./updater.cjs');
const roots=Object.freeze({criticalrgb:'CEC RGB',drift:'CEC Drift Data',
  criticalsound:'CriticalSound Data',criticalvideo:'CriticalVideo Data',criticalstudio:'CriticalStudio Data',readycheck:'CEC ReadyCheck'});
function client(product,config=products[product]){
  if(!Object.hasOwn(roots,product)||!Object.hasOwn(products,product))throw new Error('Unknown CDS product');
  async function run({action,current,channel,expected,expectedDigest}){
    if(['stage','install'].includes(action)&&(!valid(expected)||typeof expectedDigest!=='string'||
       !/^[0-9a-f]{64}$/.test(expectedDigest)))throw Object.assign(new Error('changed'),{reason:'changed'});
    // All self-updates verify the accepted MSI. Only the drawer requests branded Setup.
    return engine.run({product,action,current,channel,expected,expectedDigest,config,
      setup:false,folder:path.join(process.env.LOCALAPPDATA,roots[product],'Updates')});
  }
  async function launch(){
    const [action,channel,current,expected,digest,format]=process.argv.slice(2);
    if(action==='marketplace'||action==='marketplace-setup'){
      const report=line=>process.stdout.write(line+'\n');
      try{
        const info=await engine.prepare(channel,path.join(process.env.LOCALAPPDATA,'CEC Workspace','Packages'),
          report,{setup:action==='marketplace-setup'});
        report('verified '+info.name+' '+info.digest);
      }catch(e){report(e.reason||'offline');process.exitCode=1}
      return;
    }
    const data=await run({action,current,channel,expected:expected==='-'?undefined:expected,
      expectedDigest:digest==='-'?undefined:digest}).catch(e=>({current,repository:config.repository,
      channel,state:e.reason||'offline'}));
    process.stdout.write(product==='drift'&&format==='native'?
      [data.state,data.version||'-',data.digest||'-'].join(' '):JSON.stringify(data));
  }
  return Object.freeze({run,launch});
}
module.exports={client};
