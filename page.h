// The phone page, stored in the ESP32 and sent as it is.
#pragma once
#include <Arduino.h>

const char PHONE_PAGE[] PROGMEM = R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>ReadMate</title>
<style>
:root{--bg:#f6f1e7;--card:#fffdf8;--ink:#2b2724;--soft:#6e655c;--accent:#8a4b24;--line:#e3d9c8}
*{box-sizing:border-box}
body{margin:0 auto;padding:16px;max-width:520px;background:var(--bg);color:var(--ink);font:16px/1.45 Georgia,serif;overflow-wrap:anywhere}
h1{font-size:1.5rem;margin:0 0 8px}
h2{font-size:1.05rem;margin:0 0 8px}
p{margin:6px 0}
section{background:var(--card);border:1px solid var(--line);border-radius:12px;padding:14px;margin-bottom:12px}
button,input{font:inherit;min-height:44px;border-radius:8px;border:1px solid var(--line);padding:8px 12px}
input{width:100%;background:#fff;color:var(--ink)}
button{background:var(--accent);border-color:var(--accent);color:#fff}
button.plain{background:transparent;color:var(--accent);border-color:var(--accent)}
button:disabled{opacity:.4}
label{display:block;margin:8px 0;color:var(--soft)}
progress{width:100%;height:12px;accent-color:var(--accent)}
ul{list-style:none;padding:0;margin:0}
li{border-top:1px solid var(--line);padding:10px 0}
summary{min-height:44px;padding-top:10px;cursor:pointer}
.row{display:flex;gap:8px;flex-wrap:wrap;align-items:center}
.row input{flex:1;width:auto;min-width:90px}
.soft{color:var(--soft)}
.center{text-align:center;justify-content:center}
#clock{font-size:3.2rem;text-align:center;font-variant-numeric:tabular-nums}
#notice{color:#9b2c20;min-height:1.45em}
</style>
</head>
<body>
<h1>ReadMate</h1>
<p id="notice" role="status"></p>
<section>
  <h2>Reading timer</h2>
  <div id="clock">--:--</div>
  <p id="status" class="center soft">Connecting...</p>
  <div class="row center">
    <button id="toggle">Start</button>
    <button id="finish" class="plain" disabled>Finish and save</button>
    <button id="cancel" class="plain" disabled>Discard</button>
  </div>
</section>
<section id="now" hidden>
  <h2>Current book</h2>
  <p id="title"></p>
  <p id="author" class="soft"></p>
  <progress id="bar" max="100" value="0"></progress>
  <p id="where" class="soft"></p>
  <form id="pageForm" class="row">
    <input id="page" type="number" min="0" inputmode="numeric" aria-label="New page number" required>
    <button>Save page</button>
  </form>
</section>
<section>
  <h2>Today</h2>
  <p id="today"></p>
  <p id="total" class="soft"></p>
</section>
<section>
  <h2>My books</h2>
  <p id="empty" class="soft">No books yet. Add your first one below.</p>
  <ul id="books"></ul>
  <details>
    <summary>Add a book</summary>
    <form id="addForm">
      <label>Title<input name="title" maxlength="60" required></label>
      <label>Author<input name="author" maxlength="40"></label>
      <label>Total pages<input name="pages" type="number" min="1" max="20000" required></label>
      <label>Page you are on<input name="page" type="number" min="0" max="20000" placeholder="0"></label>
      <button>Add book</button>
    </form>
  </details>
</section>
<section>
  <h2>Settings</h2>
  <form id="setForm">
    <label>Daily goal (minutes)<input id="goal" type="number" min="1" max="600" required></label>
    <label>Timer length (minutes, 0 = no limit)<input id="timer" type="number" min="0" max="240" required></label>
    <button>Save settings</button>
  </form>
</section>
<script>
const $ = id => document.getElementById(id);
let s = null, synced = false, busy = false, offline = false;
let listKey = '', pageKey = '', setKey = '';
const two = n => String(n).padStart(2, '0');
const clock = n => (n >= 3600 ? Math.floor(n / 3600) + ':' : '') + two(Math.floor(n / 60) % 60) + ':' + two(n % 60);
const say = text => { $('notice').textContent = text; };

async function send(data) {
  const r = await fetch('/do', { method: 'POST', headers: { 'X-ReadMate': '1' }, body: new URLSearchParams(data) });
  const j = await r.json().catch(() => ({}));
  if (!r.ok) throw new Error(j.error || 'Something went wrong.');
}

async function load() {
  s = await (await fetch('/state', { cache: 'no-store' })).json();
  if (!synced || !s.dated) {
    synced = true;
    await send({ action: 'time', t: Math.floor(Date.now() / 1000) - new Date().getTimezoneOffset() * 60 });
    s = await (await fetch('/state', { cache: 'no-store' })).json();
  }
  show();
}

async function act(data) {  // one action at a time, so double taps do nothing
  if (busy) return false;
  busy = true;
  try { await send(data); say(''); await load(); return true; }
  catch (e) { say(e.message); return false; }
  finally { busy = false; }
}

function button(text, plain, onclick) {
  const b = document.createElement('button');
  b.type = 'button';
  b.textContent = text;
  if (plain) b.className = 'plain';
  b.onclick = onclick;
  return b;
}

function line(text, soft) {
  const p = document.createElement('p');
  p.textContent = text;  // never innerHTML: titles are shown as typed
  if (soft) p.className = 'soft';
  return p;
}

function show() {
  const target = s.timer * 60, idle = s.state === 'idle';
  $('clock').textContent = clock(idle ? target : target && s.elapsed < target ? target - s.elapsed : s.elapsed);
  $('status').textContent = idle ? (target ? 'Ready' : 'Ready, no time limit')
    : s.state === 'running' ? 'Reading' : s.timeUp ? 'Time is up. Finish, or resume to keep reading.' : 'Paused';
  $('toggle').textContent = idle ? 'Start' : s.state === 'running' ? 'Pause' : 'Resume';
  $('finish').disabled = $('cancel').disabled = idle;

  const book = s.books[s.current];
  $('now').hidden = !book;
  if (book) {
    const percent = Math.floor(book.page * 100 / book.pages);
    $('title').textContent = book.title;
    $('author').textContent = book.author;
    $('bar').value = percent;
    $('where').textContent = `Page ${book.page} of ${book.pages} (${percent}%)` + (book.page === book.pages ? ' - finished!' : '');
    $('page').max = book.pages;
    const key = JSON.stringify([s.current, book.title, book.page]);
    if (key !== pageKey) { pageKey = key; $('page').value = book.page; }  // do not undo typing
  }

  $('today').textContent = `${Math.floor(s.today / 60)} of ${s.goal} minutes. Streak: ${s.streak} day${s.streak === 1 ? '' : 's'}.`;
  $('total').textContent = `${(s.total / 3600).toFixed(1)} hours read in total.`;

  $('empty').hidden = s.books.length > 0;
  const key = JSON.stringify([s.books, s.current]);
  if (key !== listKey) {
    listKey = key;
    $('books').replaceChildren(...s.books.map((b, i) => {
      const item = document.createElement('li'), row = document.createElement('div');
      row.className = 'row';
      if (i !== s.current) row.append(button('Read this', false, () => act({ action: 'select', book: i })));
      row.append(button('Delete', true, () => confirm(`Delete "${b.title}"?`) && act({ action: 'delete', book: i })));
      item.append(line(b.title + (i === s.current ? ' (current)' : '')), line(`${b.author ? b.author + ' - ' : ''}page ${b.page} of ${b.pages}`, true), row);
      return item;
    }));
  }

  if (setKey !== s.goal + '/' + s.timer) {
    setKey = s.goal + '/' + s.timer;
    $('goal').value = s.goal;
    $('timer').value = s.timer;
  }
}

$('toggle').onclick = () => act({ action: 'toggle' });
$('finish').onclick = async () => { if (await act({ action: 'finish' })) say('Saved. Update your page below.'); };
$('cancel').onclick = () => confirm('Discard this session? Its time will not be saved.') && act({ action: 'cancel' });
$('pageForm').onsubmit = e => { e.preventDefault(); act({ action: 'page', book: s.current, page: $('page').value }); };
$('addForm').onsubmit = async e => {
  e.preventDefault();
  const form = e.target;
  if (await act({ action: 'add', ...Object.fromEntries(new FormData(form)) })) form.reset();
};
$('setForm').onsubmit = async e => {
  e.preventDefault();
  if (await act({ action: 'settings', goal: $('goal').value, timer: $('timer').value })) say('Settings saved.');
};

async function poll() {
  try {
    if (!busy) await load();
    if (offline) { offline = false; say(''); }
  } catch (e) {
    offline = true;
    synced = false;
    say('Cannot reach ReadMate. Trying again...');
  }
  setTimeout(poll, 1000);
}
poll();
</script>
</body>
</html>
)HTML";
