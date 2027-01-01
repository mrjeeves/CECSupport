'use strict';
const fs = require('node:fs');
const path = require('node:path');
const assert = require('node:assert/strict');
const url = 'https://www.criticalerrorcomputing.com/pages/downloads?view=cec-apps-v1';
const template = 'templates/page.cec-apps-v1.liquid';
const root = path.join(__dirname, '../work/catalog-site');
const source = path.join(__dirname, 'catalog.json');
function validate(doc) {
  assert.deepEqual(Object.keys(doc).sort(), ['apps','schema']);
  assert.equal(doc.schema, 'cec-apps-v1');
  assert(Array.isArray(doc.apps) && doc.apps.length > 0 && doc.apps.length <= 24);
  const keys = new Set(), pages = new Set();
  for (const a of doc.apps) {
    assert.deepEqual(Object.keys(a).sort(), ['about','key','page','title']);
    for (const [k,n] of [['key',32],['page',60],['title',48],['about',130]]) {
      assert(typeof a[k] === 'string' && a[k].length && a[k].trim() === a[k] && a[k].length <= n, k);
      assert(!/[\p{Cc}\p{Cf}\p{Cs}<>\u2028\u2029]/u.test(a[k]), k);
    }
    for (const id of [a.key,a.page]) assert(/^[a-z0-9]+(?:-[a-z0-9]+)*$/.test(id),id);
    assert(!keys.has(a.key) && !pages.has(a.page),'Duplicate product key or page');
    keys.add(a.key); pages.add(a.page);
  }
  assert(Buffer.byteLength(JSON.stringify(doc)) <= 16384);
  return doc;
}
function render(doc) {
  const json=JSON.stringify(validate(doc));
  // No layout or executable markup. Reject Liquid delimiters, even in strings.
  assert(!/\{[\{%#]/.test(json) && Buffer.byteLength(json)+1<=16384);
  return '{%- layout none -%}\n'+json+'\n';
}
async function main() {
  const doc=validate(JSON.parse(fs.readFileSync(source,'utf8')));
  const output=render(doc);
  if (process.argv.includes('--live') || process.argv.includes('--pages')) {
    const get = async address => {
      const response=await fetch(address,{redirect:'error',signal:AbortSignal.timeout(10000)});
      assert.equal(response.status,200,address);
      return response.text();
    };
    if(process.argv.includes('--live')){
      const body=await get(url);
      assert(Buffer.byteLength(body)<=16384);
      assert.deepEqual(validate(JSON.parse(body)),doc);
    }
    for(const app of doc.apps) await get('https://www.criticalerrorcomputing.com/pages/'+app.page);
    console.log(process.argv.includes('--live')?'Verified live catalog and pages':'Verified product pages',url);
  } else {
    fs.mkdirSync(path.join(root,'templates'),{recursive:true});
    fs.writeFileSync(path.join(root,template),output);
    console.log('Staged',template,doc.apps.length,'apps',root);
  }
}
if(require.main===module)main().catch(e=>{console.error(e.message);process.exitCode=1});
module.exports={validate,render,url,template,root};
