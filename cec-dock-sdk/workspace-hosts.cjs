'use strict';
// Build-time identities only. No URLs, installer paths, commands or update authority.
// These Tauri products have upstream NSIS and ZIP releases, not CDS MSI channels.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const crypto = require('node:crypto');
const {products} = require('./marketplace/feed.cjs');

const hosts = Object.freeze({
  allmystuff: Object.freeze({
    id: 3, identifier: 'works.allmystuff.gui', productName: 'AllMyStuff', title: 'AllMyStuff',
    binary: 'allmystuff-gui', updater: 'allmystuff-updater',
    ownerId: 770701, repository: 'mrjeeves/AllMyStuff', repositoryId: 1262638263,
  }),
  support: Object.freeze({
    id: 4, identifier: 'direct.cec.support', productName: 'CEC Support', title: 'Critical Support',
    binary: 'cec-support', updater: 'cec-support-updater',
    ownerId: 770701, repository: 'mrjeeves/CECSupport', repositoryId: 1293253831,
  }),
});

function checkRegistry(registered = products) {
  const ids = new Set(Object.values(registered).map(p => p.dock));
  for (const [key, h] of Object.entries(hosts)) {
    assert(!Object.hasOwn(registered, key) && !ids.has(h.id), 'Duplicate CDS host ' + key);
    assert(!Object.values(registered).some(p => p.repositoryId === h.repositoryId),
      'Upstream repository already has a CDS installer binding');
    ids.add(h.id);
  }
}
function host(key) {
  assert(Object.hasOwn(hosts, key), 'Unknown workspace host');
  return hosts[key];
}
function verifySource(key, root, dll) {
  const h = host(key);
  const dir = path.join(root, 'gui', 'src-tauri');
  const read = file => fs.readFileSync(path.join(dir, file), 'utf8');
  const config = JSON.parse(read('tauri.conf.json'));
  const main = config.app.windows.filter(w => w.label === 'main');
  assert.equal(main.length, 1);
  assert.equal(config.identifier, h.identifier);
  assert.equal(config.productName, h.productName);
  assert.equal(main[0].title, h.title);
  const cargo = read('Cargo.toml');
  assert(cargo.includes('name = "' + h.binary + '"'));
  assert(cargo.includes(h.updater + ' = '));
  const adapter = read('src/dock.rs');
  assert.equal(Number(adapter.match(/const PRODUCT_ID:\s*u32\s*=\s*(\d+);/)?.[1]), h.id);
  assert.deepEqual([...adapter.matchAll(/get_webview_window\("([^"]+)"\)/g)].map(m => m[1]), ['main']);
  assert.match(adapter, /CecDockAttach\(root\.0, PRODUCT_ID\)/);
  assert.doesNotMatch(adapter, /CecDockBindOffer/);
  const updater = fs.readFileSync(path.join(root, 'crates', h.updater, 'src', 'lib.rs'), 'utf8');
  assert(updater.includes('https://api.github.com/repos/' + h.repository + '/releases/latest'));
  if (key === 'support' && adapter.includes('CecMarketplaceAttach')) {
    assert.match(adapter, /CecMarketplaceAttach\(root\.0\)/);
    assert.match(read('build.rs'), /cec_dock_sdk::compile_support\(\)/);
    const rev = cargo.match(/^cec-dock-sdk = \{ git = "https:\/\/github\.com\/mrjeeves\/CECSupport", rev = "([0-9a-f]{40})" \}/m)?.[1];
    assert(rev && read('Cargo.lock').includes('rev=' + rev + '#' + rev), 'Unpinned embedded workspace');
    return {product:key, id:h.id, workspaceOnly:true, dock:'embedded', rev};
  }
  assert.doesNotMatch(adapter, /CecMarketplaceAttach/);
  const hash = crypto.createHash('sha256').update(fs.readFileSync(dll)).digest('hex');
  const pin = read('dock/WorkspacePin.h');
  assert(pin.includes('#define WORKSPACE_HASH "' + hash + '"'), 'Unexpected workspace digest');
  const folder = 'Dock-' + hash.slice(0, 24);
  assert(pin.includes(String.raw`L"CEC Shared\\` + folder + String.raw`\\CECWorkspace.dll"`));
  assert.equal(read('dock/Connector.cpp').replaceAll('\r\n','\n'),
    fs.readFileSync(path.join(__dirname,'Connector.cpp'),'utf8').replaceAll('\r\n','\n'));
  return {product:key, id:h.id, workspaceOnly:true, dock:folder, hash};
}

// Read-only release audit. Never consume asset URLs or invoke an updater here.
function auditRelease(key, repo, release) {
  const h = host(key);
  assert.equal(repo.full_name, h.repository);
  assert.equal(repo.id, h.repositoryId);
  assert.equal(repo.owner.id, h.ownerId);
  assert(!repo.archived && !repo.disabled && !repo.private);
  assert.equal(release.draft, false);
  assert.equal(release.prerelease, false);
  assert.match(release.tag_name, /^v\d+\.\d+\.\d+$/);
  const version = release.tag_name.slice(1);
  const archive = h.binary + '-windows-x86_64.zip';
  const installer = h.productName.replaceAll(' ', '.') + '_' + version + '_x64-setup.exe';
  const files = {};
  for (const name of [installer, archive, archive+'.sha256', archive+'.minisig']) {
    const found = release.assets.filter(a => a.name === name);
    if (!found.length && name.endsWith('.minisig')) continue;
    assert.equal(found.length, 1, 'Missing or ambiguous asset ' + name);
    const [file] = found;
    assert(file.state === 'uploaded' && file.size > 0);
    assert.match(file.digest, /^sha256:[0-9a-f]{64}$/);
    files[name] = {size:file.size, digest:file.digest};
  }
  return {product:key, version, files, signaturePresent:!!files[archive+'.minisig']};
}
checkRegistry();
module.exports = {hosts, checkRegistry, verifySource, auditRelease};
