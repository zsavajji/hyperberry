#!/usr/bin/env node
// openPending (main.qml): a link or a contact's numbers that start the app wait for the engine, once each.
const fs = require('fs');
const vm = require('vm');
const assert = require('assert');
const source = fs.readFileSync('app/assets/main.qml', 'utf8');
const start = source.indexOf('            function openPending()');
const body = source.slice(start, source.indexOf('            // A chat list row, for a chat', start));
function app() {
    const c = {linked: true, waited: false, pendingLink: '', pendingPhones: [], pendingCall: '', pendingNumber: {}, pendingShare: {}, pendingChat: '',
        done: [], timer: false, count: () => 1, engine: {connected: false, conn: 'offline'},
        readyWait: {start() { c.timer = true; }, stop() { c.timer = false; }},
        invites: {openExternal: u => c.done.push(u), openNumbers: (p, call) => c.done.push(p.join() + ' ' + call)}};
    vm.createContext(c); vm.runInContext(body, c);
    return c;
}
let c = app(); // the app starts by a tap on a row that calls
c.pendingPhones = ['348']; c.pendingCall = 'audio'; c.openPending();
assert(c.timer); assert.equal(c.done.length, 0);
c.engine.connected = true; c.engine.conn = 'connecting'; c.openPending(); assert.equal(c.done.length, 0);
c.engine.conn = 'ready'; c.openPending(); c.openPending();
assert.deepEqual(c.done, ['348 audio']); assert(!c.timer);
c.pendingLink = 'https://wa.me/39'; c.openPending(); assert.equal(c.done[1], 'https://wa.me/39'); // running: at once
c = app(); // no network: asked after the wait, so the failure is told; the next one waits again
c.pendingPhones = ['348']; c.openPending(); c.waited = true; c.openPending(); assert.equal(c.done.length, 1);
c.pendingPhones = ['349']; c.openPending(); assert.equal(c.done.length, 1); assert(c.timer);
console.log('pending open: ok');
