// Watershed cloud dashboard (Cloudflare Worker + D1)
//
// The Pi pushes its dashboard state to POST /push every 30 s (Bearer PUSH_KEY),
// with chart history every few minutes and its own dashboard page when that
// changes. Everyone else gets the same dashboard, served from the last push,
// behind Cloudflare Access (email one-time code). Buttons pressed here
// (rename a tank, Install now, ...) are queued and handed to the Pi in the
// reply to its next push, which carries them out on its own local API.
//
// Bindings: DB (D1), PUSH_KEY (secret), TEAM_DOMAIN, ACCESS_AUD (vars).

const ALLOWED_COMMANDS = [/^\/api\/node\/\d{1,3}$/, /^\/api\/update\/install$/, /^\/api\/hat\/reconfigure$/, /^\/api\/pump\//];
const RANGES = [24, 168, 720];

export default {
  async fetch(req, env) {
    const url = new URL(req.url);
    try {
      if (url.pathname === "/push") return await push(req, env);
      const who = await accessUser(req, env);
      if (!who) return new Response("Sign-in required", { status: 403 });
      return await viewer(req, env, url, who);
    } catch (e) {
      return json({ error: String(e && e.message || e) }, 500);
    }
  },
};

// ------------------------------------------------------------------ the Pi
async function push(req, env) {
  if (req.method !== "POST") return json({ error: "POST only" }, 405);
  const auth = req.headers.get("Authorization") || "";
  if (!env.PUSH_KEY || !safeEqual(auth, "Bearer " + env.PUSH_KEY)) return json({ error: "bad key" }, 401);
  const body = await req.json();
  const now = Date.now() / 1000;
  const put = [];
  const kv = (k, v) => put.push(env.DB.prepare(
    "INSERT INTO kv(k, v, ts) VALUES(?1, ?2, ?3) ON CONFLICT(k) DO UPDATE SET v=?2, ts=?3").bind(k, v, now));
  if (body.state) kv("state", JSON.stringify(body.state));
  if (body.page) kv("page", body.page);
  if (body.icon) kv("icon", body.icon);
  for (const [node, ranges] of Object.entries(body.history || {}))
    for (const [h, rows] of Object.entries(ranges)) kv(`history:${node}:${h}`, JSON.stringify(rows));
  if (body.history) put.push(env.DB.prepare("DELETE FROM kv WHERE k='want_history'"));
  // hand over queued commands
  const cmds = (await env.DB.prepare("SELECT id, path, body, who FROM commands ORDER BY id LIMIT 20").all()).results;
  if (cmds.length) put.push(env.DB.prepare(`DELETE FROM commands WHERE id IN (${cmds.map(c => +c.id).join(",")})`));
  if (put.length) await env.DB.batch(put);
  const want = !body.history && (await env.DB.prepare("SELECT v FROM kv WHERE k='want_history'").first())?.v;
  return json({ ok: true, commands: cmds.map(c => ({ path: c.path, body: JSON.parse(c.body || "{}"), who: c.who })),
                send_history: !!want, send_page: !(await env.DB.prepare("SELECT 1 FROM kv WHERE k='page'").first()) });
}

// ------------------------------------------------------------------ viewers
async function viewer(req, env, url, who) {
  const p = url.pathname;
  if (req.method === "GET" && (p === "/" || p === "/index.html")) {
    const row = await env.DB.prepare("SELECT v FROM kv WHERE k='page'").first();
    if (!row) return new Response("<!doctype html><meta name=viewport content='width=device-width'><body style='font-family:sans-serif;padding:2em'>"
      + "<h2>💧 Watershed</h2><p>Waiting for the base station to check in. Make sure the Pi is on and linked to the cloud.</p>",
      { headers: { "Content-Type": "text/html; charset=utf-8" } });
    return new Response(row.v, { headers: { "Content-Type": "text/html; charset=utf-8", "Cache-Control": "no-store" } });
  }
  if (req.method === "GET" && (p === "/icon.png" || p === "/favicon.ico")) {
    const row = await env.DB.prepare("SELECT v FROM kv WHERE k='icon'").first();
    if (!row) return new Response("", { status: 404 });
    return new Response(Uint8Array.from(atob(row.v), c => c.charCodeAt(0)), { headers: { "Content-Type": "image/png", "Cache-Control": "max-age=86400" } });
  }
  if (req.method === "GET" && p === "/api/state") {
    const row = await env.DB.prepare("SELECT v, ts FROM kv WHERE k='state'").first();
    if (!row) return json({ error: "no data yet" }, 503);
    const s = JSON.parse(row.v);
    const pending = (await env.DB.prepare("SELECT COUNT(*) AS n FROM commands").first()).n;
    s.pi_now = s.now;
    s.now = Date.now() / 1000;          // so old readings show as stale if the Pi stops checking in
    s.cloud = { pushed: row.ts, user: who, pending };
    return json(s);
  }
  if (req.method === "GET" && p === "/api/history") {
    const node = parseInt(url.searchParams.get("node") || "1", 10);
    const hours = parseFloat(url.searchParams.get("hours") || "24");
    const h = RANGES.find(r => r >= hours) || RANGES[RANGES.length - 1];
    const row = await env.DB.prepare("SELECT v FROM kv WHERE k=?1").bind(`history:${node}:${h}`).first();
    await env.DB.prepare("INSERT INTO kv(k, v, ts) VALUES('want_history', '1', ?1) ON CONFLICT(k) DO UPDATE SET v='1', ts=?1").bind(Date.now() / 1000).run();
    return json(row ? JSON.parse(row.v) : []);
  }
  if (req.method === "POST" && ALLOWED_COMMANDS.some(r => r.test(p))) {
    const text = (await req.text()).slice(0, 4000) || "{}";
    JSON.parse(text);
    await env.DB.prepare("INSERT INTO commands(path, body, who, ts) VALUES(?1, ?2, ?3, ?4)").bind(p, text, who, Date.now() / 1000).run();
    return json({ ok: true, queued: true });
  }
  return json({ error: "not found" }, 404);
}

// ------------------------------------------------------------------ Cloudflare Access
let CERTS = null, CERTS_AT = 0;
async function accessUser(req, env) {
  const jwt = req.headers.get("Cf-Access-Jwt-Assertion");
  if (!jwt) return null;
  const [h64, p64, s64] = jwt.split(".");
  const header = JSON.parse(b64text(h64)), payload = JSON.parse(b64text(p64));
  const aud = Array.isArray(payload.aud) ? payload.aud : [payload.aud];
  if (!aud.includes(env.ACCESS_AUD) || payload.exp < Date.now() / 1000) return null;
  if (!CERTS || Date.now() - CERTS_AT > 3600e3) {
    CERTS = (await (await fetch(`https://${env.TEAM_DOMAIN}/cdn-cgi/access/certs`)).json()).keys;
    CERTS_AT = Date.now();
  }
  const jwk = CERTS.find(k => k.kid === header.kid);
  if (!jwk) { CERTS = null; return null; }
  const key = await crypto.subtle.importKey("jwk", jwk, { name: "RSASSA-PKCS1-v1_5", hash: "SHA-256" }, false, ["verify"]);
  const ok = await crypto.subtle.verify("RSASSA-PKCS1-v1_5", key, b64bytes(s64), new TextEncoder().encode(h64 + "." + p64));
  return ok ? (payload.email || "user") : null;
}

const b64bytes = s => Uint8Array.from(atob(s.replace(/-/g, "+").replace(/_/g, "/") + "===".slice((s.length + 3) % 4)), c => c.charCodeAt(0));
const b64text = s => new TextDecoder().decode(b64bytes(s));
function safeEqual(a, b) {
  if (a.length !== b.length) return false;
  let d = 0;
  for (let i = 0; i < a.length; i++) d |= a.charCodeAt(i) ^ b.charCodeAt(i);
  return d === 0;
}
const json = (o, status = 200) => new Response(JSON.stringify(o), { status, headers: { "Content-Type": "application/json", "Cache-Control": "no-store" } });
