const fs = require('fs');
const vm = require('vm');
const assert = require('assert');
const source = fs.readFileSync('app/assets/MentionBar.qml', 'utf8');
function extract(name) {
    const start = source.indexOf('    function ' + name + '(');
    assert(start >= 0, name);
    const body = source.indexOf('{', start);
    let depth = 1, i = body + 1;
    while (depth && i < source.length) { if (source[i] === '{') depth++; else if (source[i] === '}') depth--; i++; }
    assert.equal(depth, 0, name);
    return source.slice(start, i);
}
let clears = 0, appends = 0;
const ctx = {people: [], indexedPeople: [], mentioned: [], queryText: '', group: true, count: 0,
    field: {text: '', editor: {}, requestFocus() {}},
    matches: {items: [], clear() { clears++; this.items = []; }, append(p) { appends++; this.items.push(p); }, size() { return this.items.length; }}};
vm.createContext(ctx);
vm.runInContext(['reindex', 'clearMatches', 'find', 'pick', 'take'].map(extract).join('\n'), ctx);
ctx.people = [{name: 'Alice $mith', jid: 'a'}, {name: 'Bob Alice', jid: 'b'}, {name: 'Alice', me: true}];
ctx.reindex(); ctx.find('hello'); assert.equal(clears, 0); assert.equal(appends, 0);
for (let i = 1024; i >= 0; --i) ctx.find('a'.repeat(i));
assert.equal(ctx.queryText, ''); assert.equal(clears, 0); assert.equal(appends, 0);
ctx.find('@ali'); assert.equal(ctx.count, 2);
ctx.field.text = '@ali'; ctx.pick(ctx.people[0]); assert.equal(ctx.field.text, '@Alice $mith '); assert.equal(ctx.take(ctx.field.text).length, 1);
ctx.find(ctx.field.text); ctx.reindex(); assert.equal(ctx.take(ctx.field.text)[0].jid, 'a');
ctx.find(''); assert.equal(ctx.mentioned.length, 0);
ctx.find('@$mi'); assert.equal(ctx.count, 1);
ctx.people = [{name: 'Smith', jid: 'c'}]; ctx.find('@smi'); ctx.reindex(); assert.equal(ctx.matches.items[0].jid, 'c');
ctx.group = false; ctx.find('@smi'); assert.equal(ctx.count, 0); const n = appends; ctx.find('@'); assert.equal(appends, n);
ctx.group = true; ctx.find('@'); assert.equal(ctx.count, 1); ctx.find(''); ctx.find(''); assert.equal(ctx.count, 0);
console.log('mention bar tests passed');
