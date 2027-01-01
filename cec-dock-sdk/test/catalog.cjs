const {test}=require('node:test'), assert=require('node:assert/strict');
const {render,validate}=require('../marketplace/catalog.cjs');
const catalog=require('../marketplace/catalog.json');
const first=catalog.apps[0];
test('Shopify body round trips and contains no site layout',()=>{
  assert.deepEqual(JSON.parse(render(catalog).split('\n')[1]),catalog);
});
test('a private example cannot change the six native installer bindings',()=>{
  const preview=require('./catalog-expanded.json');
  assert.equal(validate(preview).apps.length,4);
  assert.deepEqual(Object.keys(require('../marketplace/feed.cjs').products).sort(),['criticalrgb','criticalsound','criticalstudio','criticalvideo','drift','readycheck']);
});
test('the publisher rejects paths, hidden text, duplicates, commands and markup',()=>{
  for(const patch of [{page:'../x'},{page:'https://example.com'},{exe:'bad'},{key:'a--b'},
                     {title:'\u202eexample'},{title:'{% render "x" %}'},{about:'<script>'}]){
    assert.throws(()=>render({...catalog,apps:[{...first,...patch}]}));
  }
  assert.throws(()=>render({...catalog,apps:[first,first]}));
  assert.throws(()=>render({...catalog,schema:'unknown'}));
  assert.throws(()=>render({...catalog,apps:[]}));
});
