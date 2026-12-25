import fs from 'node:fs';
import assert from 'node:assert/strict';

const source = fs.readFileSync(new URL('../../app/src/main/kotlin/com/vdl/kong520/web/MusicHttpBridge.kt', import.meta.url), 'utf8');
const match = source.match(/private const val SCRIPT = """([\s\S]*?)"""/);
assert(match, 'bridge script missing');
const records = [];
globalThis.window = globalThis;
globalThis.fetch = async () => { throw new Error('original fetch must not run for POST'); };
globalThis.XMLHttpRequest = class {
  open() {}
  setRequestHeader() {}
  send() { throw new Error('original send must not run for POST'); }
};
globalThis.InfiniteTextureHttp = {
  post(url, headers, body) {
    records.push({url, headers: JSON.parse(headers), body: Buffer.from(body, 'base64')});
    return JSON.stringify({status: 200, body: Buffer.from('ok').toString('base64'), headers: {'content-type': 'text/plain'}});
  }
};
new Function(match[1])();

const form = new FormData();
form.append('name', 'value');
form.append('file', new Blob(['abc'], {type: 'text/plain'}), 'a.txt');
const response = await fetch('http://music.infinitex.icu/post', {method: 'POST', body: form});
assert.equal(response.status, 200);
assert.equal(await response.text(), 'ok');
let last = records.at(-1);
const multipart = Object.entries(last.headers).find(([key]) => key.toLowerCase() === 'content-type');
assert(multipart && multipart[1].startsWith('multipart/form-data; boundary='));
const boundary = multipart[1].split('boundary=')[1];
const formText = last.body.toString('utf8');
assert(formText.includes('--' + boundary + '\r\n'));
assert(formText.includes('name="name"\r\n\r\nvalue\r\n'));
assert(formText.includes('name="file"; filename="a.txt"'));
assert(formText.includes('Content-Type: text/plain\r\n\r\nabc\r\n'));
assert(formText.endsWith('--' + boundary + '--\r\n'));

await fetch('http://music.infinitex.icu/blob', {method: 'POST', body: new Blob(['hello'], {type: 'text/plain'})});
last = records.at(-1);
assert.equal(last.body.toString('utf8'), 'hello');
assert.equal(Object.entries(last.headers).find(([key]) => key.toLowerCase() === 'content-type')[1], 'text/plain');

await new Promise((resolve, reject) => {
  const xhr = new XMLHttpRequest();
  xhr.open('POST', 'http://music.infinitex.icu/xhr');
  xhr.onload = resolve;
  xhr.onerror = reject;
  xhr.send(new Blob(['xhr-body'], {type: 'application/octet-stream'}));
});
assert.equal(records.at(-1).body.toString('utf8'), 'xhr-body');
await new Promise((resolve, reject) => {
  const xhr = new XMLHttpRequest();
  xhr.open('POST', 'http://music.infinitex.icu/xhr-array');
  xhr.responseType = 'arraybuffer';
  let progress = false;
  let loaded = false;
  xhr.onprogress = () => { progress = true; };
  xhr.onloadend = () => { loaded = true; };
  xhr.onload = () => {
    assert(xhr.response instanceof ArrayBuffer);
    assert.equal(Buffer.from(xhr.response).toString('utf8'), 'ok');
    assert.equal(xhr.responseURL, 'http://music.infinitex.icu/xhr-array');
  };
  xhr.onerror = reject;
  xhr.send('array');
  setTimeout(() => {
    try {
      assert(progress && loaded);
      resolve();
    } catch (error) { reject(error); }
  }, 0);
});
const beforeAbort = records.length;
await new Promise((resolve, reject) => {
  const xhr = new XMLHttpRequest();
  let aborted = false;
  let ended = false;
  xhr.open('POST', 'http://music.infinitex.icu/abort');
  xhr.onabort = () => { aborted = true; };
  xhr.onloadend = () => { ended = true; };
  xhr.onerror = reject;
  xhr.send('never');
  xhr.abort();
  setTimeout(() => {
    try {
      assert(aborted && ended && records.length === beforeAbort);
      resolve();
    } catch (error) { reject(error); }
  }, 0);
});
console.log('PASS music HTTP bridge fetch/XHR Blob, FormData, ArrayBuffer response and abort/progress checks');
