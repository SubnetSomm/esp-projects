const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const html = fs.readFileSync(path.join(__dirname, '../web/index.html'), 'utf8');
const ids = new Set([...html.matchAll(/id="([^"]+)"/g)].map(m => m[1]));
const elements = {};
for (const id of ids) elements[id] = {
  value: '', checked: false, dataset: {}, style: {}, disabled: false,
  textContent: '', innerHTML: '', required: false,
  classList: {toggle() {}, add() {}, remove() {}},
  replaceChildren() {}, appendChild() {},
  setAttribute() {}, querySelector() { return {disabled: false}; },
};
const context = vm.createContext({
  console, URLSearchParams, AbortSignal: {timeout() {}},
  fetch: () => new Promise(() => {}), setInterval() {}, setTimeout() {},
  window: {addEventListener() {}},
  document: {
    activeElement: null, addEventListener() {}, querySelectorAll() { return []; },
    getElementById(id) { assert.ok(elements[id], 'Missing dashboard element: ' + id); return elements[id]; },
  },
});
vm.runInContext(html.match(/<script>([\s\S]*?)<\/script>/)[1], context);
const state = {
  soilValid: true, moisture: 40, raw: 2800, mode: 'monitor', sampleAge: 2,
  nextSample: 58, monitorInterval: 60, wateringRemaining: 600,
  batteryMv: 3822, batteryPercent: 64, storage: true, records: 2653,
  dry: 2959, wet: 2574, advice: 'moisture_okay', led: 'joined_monitor',
  wifi: {mode: 'join', joined: true, ssid: 'Test network', passwordSaved: true},
  homeAssistant: {enabled: true, host: 'broker.local', port: 1883,
    username: 'test-user', passwordSaved: true, connected: true, state: 0},
};
context.testState = state;
vm.runInContext('state = testState; render()', context);
assert.match(elements.modeNote.textContent, /1m 0s/);
assert.match(elements.haStatus.textContent, /Connected/);
assert.equal(elements.haHost.value, 'broker.local');
elements.haHost.value = 'edited.local'; elements.haForm.oninput();
vm.runInContext('render()', context);
assert.equal(elements.haHost.value, 'edited.local'); // polling never destroys edits
state.homeAssistant.connected = false; state.wifi.joined = false;
vm.runInContext('render()', context);
assert.match(elements.haStatus.textContent, /Join your home Wi-Fi/);
elements.haPassword.value = 'test-private-password';
context.calls = [];
vm.runInContext('api = async (url, body) => { calls.push({url, body}); return testState; }; busy = false;', context);
(async () => {
  await elements.haForm.onsubmit({preventDefault() {}});
  assert.equal(context.calls.length, 1);
  assert.equal(context.calls[0].url, '/api/home-assistant');
  assert.equal(context.calls[0].body.host, 'edited.local');
  assert.equal(context.calls[0].body.password, 'test-private-password');
  assert.equal(elements.haPassword.value, '');
  assert.equal(elements.haSave.disabled, false);
  assert.equal(elements.haForm.dataset.dirty, undefined);
  elements.haForm.oninput(); elements.haPassword.value = 'keep-on-error';
  vm.runInContext('api = async () => { throw new Error("Rejected settings"); };', context);
  await elements.haForm.onsubmit({preventDefault() {}});
  assert.equal(elements.haSave.disabled, false);
  assert.equal(elements.haPassword.value, 'keep-on-error');
  assert.match(elements.error.textContent, /Rejected settings/);
  console.log('Home Assistant dashboard controls and rendering passed');
})().catch(error => {console.error(error); process.exitCode = 1;});
