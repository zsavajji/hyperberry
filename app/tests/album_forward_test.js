#!/usr/bin/env node
// Forwarding an album (MessageList.qml): when it asks, and which messages each answer sends.
const fs = require('fs');
const vm = require('vm');
const assert = require('assert');
const source = fs.readFileSync('app/assets/MessageList.qml', 'utf8');
const functions = source.slice(source.indexOf('    function forward(msg, picked)'), source.indexOf('    function edit(msg)'));
function run(msg, picked) {
    const c = {sent: null, items: [], shown: false, qsTr: s => ({arg: n => s.replace('%1', n), toString: () => s}),
        nav: {forwardPick(f) { c.sent = f; }},
        albumDialog: {clearList() { c.items = []; }, appendItem(t) { c.items.push(String(t)); }, show() { c.shown = true; }}};
    c.list = c; c.jid = 'chat';
    vm.createContext(c); vm.runInContext(functions, c); c.forward(msg, picked);
    return JSON.parse(JSON.stringify({sent: c.sent, items: c.items, shown: c.shown, ids: c.albumDialog.ids, one: c.albumDialog.one}));
}
const m = (id, more) => Object.assign({id, media: 'photo', forwardable: true}, more);
const album = members => Object.assign({}, members[0], {media: '', album: members});
let r = run(Object.assign(m('x'), {album: []}), '');
assert(!r.shown); assert.deepEqual(r.sent, {chat: 'chat', ids: ['x']});
const four = [m('a'), m('b'), m('c', {media: 'video'}), m('d')];
r = run(album(four), 'b');
assert(r.shown && !r.sent); assert.deepEqual(r.ids, ['a', 'b', 'c', 'd']); assert.equal(r.one, 'b');
assert.deepEqual(r.items, ['Whole album (4)', 'Only this photo']);
assert.equal(run(album(four), 'c').items[1], 'Only this video');
r = run(album(four), ''); // the trackpad's menu
assert.equal(r.one, 'a'); assert.equal(r.items[1], 'Only the first one');
r = run(album([m('a'), m('b'), m('c', {forwardable: false}), m('d', {outbox: true})]), 'a');
assert.deepEqual(r.ids, ['a', 'b']); // still sending or failed: left out
r = run(album([m('a', {forwardable: false}), m('b'), m('c', {forwardable: false}), m('d', {forwardable: false})]), 'b');
assert(!r.shown); assert.deepEqual(r.sent.ids, ['b']); // the only one left: no question
console.log('album forward: ok');
