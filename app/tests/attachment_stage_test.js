#!/usr/bin/env node
const fs = require('fs');
const vm = require('vm');
const assert = require('assert');
const source = fs.readFileSync('app/assets/ChatInput.qml', 'utf8');
const functions = source.slice(source.indexOf('    function stopAttachmentSend()'), source.indexOf('    function openStickers()'));
function setup() {
    const calls = [];
    const bar = {asFile: false};
    const c = {calls, staged: '', originalPath: '', stagedInfo: {}, preparing: false, editingAttachment: false,
        pendingSend: null, sendingPath: '', sendingMentions: [], stagedPng: false, stagedJpeg: true,
        composer: {text: '', requestFocus() {}}, mentionBar: {mentioned: [], take() { return []; }},
        engine: {linked: true}, messages: {}, chat: {jid: 'chat'},
        opener: {stageAttachment() { return {name: 'photo', preparing: true}; }, cancelAttachment() {}, editPicture() {}, keepAttachment(p) { calls.push(['keep', p]); }, videoPoster() {}},
        outbox: {send(type, args) { calls.push([type, args]); }},
        chatCtl: {editing: false, quote: 'q', quoteId() { return this.quote; }, cancelReply() { this.quote = ''; }, send(text) { calls.push(['text', text]); return this.ok !== false; }},
        sendLater: {active: false, start() { this.active = true; }, stop() { this.active = false; }},
        stagedBar() { return bar; }, offline() { calls.push(['offline']); }};
    c.input = c;
    vm.createContext(c); vm.runInContext(functions, c);
    c.tick = () => { if (c.sendLater.active) { c.sendLater.active = false; c.sendNow(); } };
    return c;
}
const info = {name: 'photo', picture: true, photo: {width: 10, height: 20, thumb: 'thumb'}};
{
    const c = setup(); c.stage('original.jpg'); c.composer.text = 'caption'; c.send(); c.send();
    assert.equal(c.calls.length, 0); c.prepared('prepared.jpg', info); assert(c.sendLater.active); c.tick(); c.tick();
    const media = c.calls.filter(x => x[0] === 'media.send'); assert.equal(media.length, 1);
    assert.equal(media[0][1].path, 'prepared.jpg'); assert.equal(media[0][1].caption, 'caption'); assert.equal(media[0][1].quote, 'q'); assert.equal(media[0][1].width, 10); assert.equal(media[0][1].thumb, 'thumb');
}
{
    const c = setup(); c.stagedPng = true; c.stagedJpeg = false; c.stage('original.png'); c.stagedBar().asFile = true; c.composer.text = 'text'; c.send(); c.prepared('prepared.jpg', info); c.tick();
    assert.equal(c.calls.find(x => x[0] === 'media.send')[1].path, 'original.png'); assert(c.calls.some(x => x[0] === 'text' && x[1] === 'text'));
}

for (const afterPrepared of [false, true]) {
    const c = setup(); c.stage('a.jpg'); c.composer.text = 'caption'; c.send();
    if (afterPrepared) c.prepared('b.jpg', info);
    c.unstage(); c.prepared('b.jpg', info); c.tick(); assert(!c.calls.some(x => x[0] === 'media.send'));
}
for (const change of ['text', 'quote']) {
    const c = setup(); c.stage('a.jpg'); c.composer.text = 'caption'; c.send();
    if (change === 'text') c.composer.text = 'new'; else { c.chatCtl.quote = 'new'; c.replyChanged(); }
    c.prepared('b.jpg', info); c.tick(); assert(!c.calls.some(x => x[0] === 'media.send'));
}
{
    const c = setup(); c.composer.text = 'hello'; c.send(); c.tick(); assert(c.calls.some(x => x[0] === 'text' && x[1] === 'hello'));
    c.chatCtl.ok = false; c.composer.text = 'failed'; c.send(); c.tick(); assert.equal(c.composer.text, 'failed'); assert(c.calls.some(x => x[0] === 'offline'));
}
{
    const c = setup(); c.stage('a.jpg'); c.editAttachment(); c.resumeAttachment(); assert(c.preparing); assert(!c.editingAttachment); assert.equal(c.originalPath, 'a.jpg');
}
assert(/id:\s*sendLater\s+interval:\s*50\s+singleShot:\s*true/.test(source));
{
    const c = setup(); c.stage('a.jpg'); c.stagedBar().asFile = true; c.editAttachment(); c.resumeAttachment('edited.jpg');
    assert.equal(c.originalPath, 'edited.jpg'); assert(c.stagedBar().asFile); assert(c.preparing);
}
for (const replace of [false, true]) {
    const c = setup(); c.stage('a.jpg'); c.editAttachment();
    if (replace) c.stage('replacement.jpg'); else c.unstage();
    c.resumeAttachment('stale.jpg'); assert.equal(c.originalPath, replace ? 'replacement.jpg' : '');
}
{
    const c = setup(); c.stage('a.jpg'); c.composer.text = 'caption'; c.send(); c.engine.linked = false; c.linkedChanged(); c.prepared('b.jpg', info); c.tick();
    assert(!c.calls.some(x => x[0] === 'media.send'));
}
for (const reason of ['file', 'reply']) {
    const c = setup(); c.stage('a.jpg'); c.composer.text = 'caption'; c.send(); c.prepared('b.jpg', info);
    if (reason === 'file') { c.stagedBar().asFile = true; c.stopAttachmentSend(); }
    else { c.chatCtl.quote = 'changed'; c.replyChanged(); }
    c.tick(); assert.equal(c.composer.text, 'caption'); assert(!c.calls.some(x => x[0] === 'media.send'));
}
{
    const c = setup(); c.stage('original.jpg'); c.stagedBar().asFile = true; c.send(); c.prepared('prepared.jpg', info); c.tick();
    const args = c.calls.find(x => x[0] === 'media.send')[1];
    assert.equal(args.path, 'original.jpg'); assert.equal(args.file, true); assert.equal(args.width, undefined); assert.equal(args.thumb, undefined);
}
console.log('attachment stage tests passed');
