// What the page makes of the node's reply to an upload (API.upload in hoptics/web/app.js). Run: node harness/web/upload_test.js
const fs = require("fs"), path = require("path");
const src = fs.readFileSync(path.join(__dirname, "../../hoptics/web/app.js"), "utf8").replace(/\r/g, "");
let n = 0, fails = 0;
const ok = (c, what) => { n++; if (!c) { fails++; console.log("FAIL: " + what); } };
const from = src.indexOf("  upload(url, file, progress) {"), to = src.indexOf("\n  },\n", from);
ok(from > 0 && to > from, "found API.upload in app.js");
let status = 200, text = "";
class XMLHttpRequest { // answers as soon as it is sent
  constructor() { this.upload = {}; }
  open() {} setRequestHeader() {}
  send() { if (!status) return this.onerror(); this.status = status; this.responseText = text; this.onload(); }
}
const API = new Function("XMLHttpRequest", "return {\n" + src.slice(from, to) + "\n  },\n};")(XMLHttpRequest);
const reply = async (s, t) => { status = s; text = t; return JSON.stringify(await API.upload("/api/update", {}, () => {})); };
(async () => {
  ok(await reply(200, '{"ok":true,"confirm":true}') === '{"ok":true,"confirm":true}', "an update waiting for a tap on the node says so");
  for (const t of ['{"ok":true}', '{"ok":true,"confirm":"yes"}', "", "not json", "null"])
    ok(await reply(200, t) === '{"ok":true,"confirm":false}', "no tap asked for: " + t);
  ok(await reply(400, '{"error":"That firmware is for a different board"}') === '{"ok":false,"status":400,"error":"That firmware is for a different board"}', "a refusal keeps its reason");
  ok(await reply(503, "null") === '{"ok":false,"status":503,"error":"No answer (503)"}', "a refusal with no reason");
  ok(await reply(0) === '{"ok":false,"error":"The connection dropped"}', "a dropped connection");
  console.log(fails ? `upload_test: ${fails} of ${n} failed` : `upload_test: ${n} checks passed`);
  process.exit(fails ? 1 : 0);
})().catch((e) => { console.log("upload_test: " + e); process.exit(1); });
