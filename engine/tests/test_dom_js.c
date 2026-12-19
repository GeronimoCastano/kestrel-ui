#define _POSIX_C_SOURCE 200809L
#include "kui/kui_dom.h"
#include "kui/kui_js.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

/* Run the same script in Chromium to refresh the expected DOM trace. */
static const char move_trace[] =
    "(() => {"
    "const a = document.createElement('section'), b = document.createElement('section');"
    "document.body.appendChild(a); document.body.appendChild(b);"
    "const x = document.createElement('i'), y = document.createElement('i');"
    "x.id = 'moved'; x.memo = 42; a.appendChild(x); a.appendChild(y);"
    "const checks = []; const err = fn => {try {fn();return 'ok'} catch(e) {return e.name}};"
    "checks.push(document.querySelector('#moved') === x, a.firstElementChild === x);"
    "checks.push(a.appendChild(x) === x, a.firstElementChild === y, y.nextElementSibling === x);"
    "checks.push(a.insertBefore(x,y) === x, a.insertBefore(x,x) === x, x.nextElementSibling === y);"
    "checks.push(b.appendChild(x) === x, x.parentElement === b, document.querySelector('#moved').memo);"
    "checks.push(err(() => a.removeChild(x)), err(() => a.insertBefore(y,x)), err(() => x.appendChild(b)));"
    "checks.push(b.firstElementChild === x, a.firstElementChild === y, err(() => a.insertBefore(y,{})));"
    "b.removeChild(x); checks.push(x.parentElement === null); a.appendChild(x);"
    "a.textContent = ''; checks.push(a.children.length, y.nextElementSibling === null);"
    "b.appendChild(y); checks.push(b.children.length); a.remove(); b.remove();"
    "return checks.join(',');})()";

static const char event_trace[] =
    "(() => {\n"
    "const log = [], btn = document.createElement('button'), parent = document.createElement('section');\n"
    "let ancestor = parent;\n"
    "for (let i=0; i<48; i++) {const n = document.createElement('div'); ancestor.appendChild(n); ancestor=n;}\n"
    "ancestor.appendChild(btn); document.body.appendChild(parent);\n"
    "const mark = (name, obj) => function(e) {log.push(name + e.eventPhase + (e.currentTarget === obj && this === obj && e.target === btn ? '' : '!'))};\n"
    "const later = mark('late',btn), removed = mark('removed',btn);\n"
    "const winB = mark('winB',window), docB = mark('docB',document);\n"
    "window.addEventListener('click',winB); document.addEventListener('click',docB);\n"
    "const docC = mark('docC',document), winC = mark('winC',window);\n"
    "document.addEventListener('click',docC,true); window.addEventListener('click',winC,{capture:true});\n"
    "parent.addEventListener('click',mark('parent',parent));\n"
    "let kept;\n"
    "btn.addEventListener('click',function(e) {kept=e; log.push('bubble'+e.eventPhase); this.removeEventListener('click',removed); this.addEventListener('click',later); this.remove();}, {once:true});\n"
    "btn.addEventListener('click',removed);\n"
    "const cap = mark('cap',btn); btn.addEventListener('click',cap,true); btn.addEventListener('click',cap,{capture:true});\n"
    "const obj = {handleEvent(e) {log.push(this===obj ? 'object':'badThis'); e.preventDefault(); log.push(e.defaultPrevented);}};\n"
    "btn.addEventListener('click',obj,{passive:true});\n"
    "btn.addEventListener('click',e => {e.preventDefault(); log.push(e.defaultPrevented);});\n"
    "btn.click(); log.push(kept.eventPhase, kept.currentTarget === null, kept.target === btn);\n"
    "btn.click();\n"
    "const separate = document.createElement('button'); const calls=[];\n"
    "separate.addEventListener('click',e=>{calls.push('stop'); e.stopPropagation();});\n"
    "separate.addEventListener('click',e=>{calls.push('immediate'); e.stopImmediatePropagation();});\n"
    "separate.addEventListener('click',()=>calls.push('never')); separate.click(); log.push(calls.join('/'));\n"
    "const again = document.createElement('button'); again.addEventListener('click',()=>{log.push('once'); again.click();},{once:true});\n"
    "again.addEventListener('click',()=>log.push('after')); again.click();\n"
    "window.removeEventListener('click',winB);window.removeEventListener('click',winC,true);\n"
    "document.removeEventListener('click',docB);document.removeEventListener('click',docC,true);parent.remove();\n"
    "return log.join(',');\n"
    "})()\n";

/* Runs the host's frame ticks so queued fetch results settle and their promises run. */
static void pump(KuiJs *js, int ticks) {
    for (int i = 0; i < ticks; i++) kui_js_tick(js, 16.0);
}

int main(void) {
    KuiDom *dom = kui_dom_create();
    KuiDomNode *html = kui_dom_element(dom, "html");
    KuiDomNode *body = kui_dom_element(dom, "body");
    kui_dom_append(dom, html, body);
    KuiDomNode *title = kui_dom_element(dom, "h1");
    kui_dom_set_attribute(dom, title, "id", "title");
    kui_dom_append(dom, body, title);
    KuiDomNode *button = kui_dom_element(dom, "button");
    kui_dom_set_attribute(dom, button, "class", "primary");
    kui_dom_append(dom, body, button);
    kui_dom_append(dom, button, kui_dom_text(dom, "Save"));

    KuiJs *js = kui_js_create(dom);
    CHECK(js != NULL);
    char error[256];
    CHECK(kui_js_eval(js,
        "document.querySelector('#title').textContent = 'Hello';\n"
        "document.querySelector('button').classList.add('active');\n"
        "document.querySelector('button').setAttribute('data-state','on');\n"
        "3 + 4\n", "app.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "7") == 0);
    CHECK(kui_js_eval(js, "let pointerEvent = null; document.querySelector('button').addEventListener('click', e => { pointerEvent = [e.clientX, e.clientY, e.button, e.shiftKey]; }); 0",
                      "pointer-event.js", error, sizeof(error)));
    kui_js_set_event_pointer(js, 12.0, 34.0, 0, 1);
    CHECK(kui_js_dispatch(js, button, "click"));
    CHECK(kui_js_eval(js, "pointerEvent.join(',')", "pointer-event.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "12,34,0,true") == 0);
    CHECK(kui_js_eval(js, "let keyEvent = null; document.querySelector('button').addEventListener('keydown', e => { keyEvent = [e.key, e.keyCode, e.repeat, e.shiftKey]; }); 0",
                      "key-event.js", error, sizeof(error)));
    kui_js_set_event_key(js, "A", 65, true, 1);
    CHECK(kui_js_dispatch(js, button, "keydown"));
    CHECK(kui_js_eval(js, "keyEvent.join(',')", "key-event.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "A,65,true,true") == 0);
    CHECK(kui_js_eval(js, "const defeat = document.createElement('button'); const stop = e => e.preventDefault(); defeat.addEventListener('click', stop); defeat.click(); 0",
                      "prevent-default.js", error, sizeof(error)));
    CHECK(kui_js_last_default_prevented(js));
    CHECK(kui_js_eval(js, "const allow = document.createElement('button'); allow.click(); 0",
                      "allow-default.js", error, sizeof(error)));
    CHECK(!kui_js_last_default_prevented(js));

    CHECK(kui_js_eval(js,
        "const observed = document.createElement('div'); document.body.appendChild(observed);\n"
        "const seen = []; const observer = new MutationObserver(list => {\n"
        "  for (const record of list) seen.push(record.type + ':' + (record.attributeName || '') + ':' + record.addedNodes.length);\n"
        "});\n"
        "observer.observe(observed, {childList: true, attributes: true, subtree: true});\n"
        "observed.setAttribute('data-live', '1');\n"
        "const child = document.createElement('span'); observed.appendChild(child);\n"
        "child.setAttribute('data-child', '1'); 0",
        "mutation-observer.js", error, sizeof(error)));
    CHECK(kui_js_eval(js, "seen.join(',')", "mutation-observer.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "attributes:data-live:0,childList::1,attributes:data-child:0") == 0);

    CHECK(strcmp(kui_dom_attribute(title, "class"), "active") == 0 || kui_dom_class_contains(button, "active"));
    CHECK(kui_dom_class_contains(button, "active"));
    CHECK(strcmp(kui_dom_attribute(button, "data-state"), "on") == 0);
    KuiDomNode *text = kui_dom_first_child(title);
    CHECK(text != NULL && kui_dom_is_text(text));
    CHECK(strcmp(kui_dom_text_value(text), "Hello") == 0);

    CHECK(kui_js_eval(js,
        "const p = document.createElement('p');\n"
        "p.textContent = 'New copy';\n"
        "document.querySelector('body').appendChild(p);\n"
        "document.querySelector('p').textContent\n", "dom.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "New copy") == 0);
    KuiDomNode *paragraph = kui_dom_query(dom, html, "p");
    CHECK(paragraph != NULL);
    KuiDomNode *copy = kui_dom_first_child(paragraph);
    CHECK(copy != NULL && strcmp(kui_dom_text_value(copy), "New copy") == 0);

    CHECK(kui_js_eval(js,
        "let clicks = 0;\n"
        "document.querySelector('button').addEventListener('click', () => { clicks += 1; });\n"
        "clicks\n", "events.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "0") == 0);
    CHECK(kui_js_dispatch(js, button, "click"));
    CHECK(kui_js_dispatch(js, button, "click"));
    CHECK(kui_js_eval(js, "clicks", "events.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "2") == 0);

    CHECK(kui_js_eval(js,
        "let ticks = 0;\n"
        "setTimeout(() => { ticks += 1; }, 50);\n"
        "requestAnimationFrame(() => { ticks += 10; });\n"
        "ticks\n", "timers.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "0") == 0);
    kui_js_tick(js, 20.0);
    CHECK(kui_js_eval(js, "ticks", "timers.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "10") == 0);
    kui_js_tick(js, 40.0);
    CHECK(kui_js_eval(js, "ticks", "timers.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "11") == 0);

    KuiDomNode *outer = kui_dom_element(dom, "div");
    kui_dom_set_attribute(dom, outer, "id", "outer");
    KuiDomNode *inner = kui_dom_element(dom, "button");
    kui_dom_set_attribute(dom, inner, "id", "inner");
    kui_dom_append(dom, body, outer);
    kui_dom_append(dom, outer, inner);
    CHECK(kui_js_eval(js,
        "const order = [];\n"
        "const outer = document.querySelector('#outer');\n"
        "const inner = document.querySelector('#inner');\n"
        "outer.addEventListener('click', () => order.push('outer-capture'), true);\n"
        "outer.addEventListener('click', () => order.push('outer-bubble'));\n"
        "inner.addEventListener('click', () => order.push('inner'));\n"
        "order\n", "bubble.js", error, sizeof(error)));
    CHECK(kui_js_dispatch(js, inner, "click"));
    CHECK(kui_js_eval(js, "order.join(',')", "bubble.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "outer-capture,inner,outer-bubble") == 0);

    CHECK(kui_js_eval(js,
        "order.length = 0;\n"
        "inner.addEventListener('click', (event) => { order.push('stop'); event.stopPropagation(); });\n"
        "order\n", "stop.js", error, sizeof(error)));
    CHECK(kui_js_dispatch(js, inner, "click"));
    CHECK(kui_js_eval(js, "order.join(',')", "stop.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "outer-capture,inner,stop") == 0);

    CHECK(kui_js_eval(js,
        "localStorage.setItem('theme', 'dark');\n"
        "sessionStorage.setItem('tab', 'one');\n"
        "localStorage.getItem('theme') + ':' + sessionStorage.getItem('tab')\n",
        "storage.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "dark:one") == 0);
    CHECK(kui_js_eval(js, "localStorage.getItem('missing')", "storage.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "null") == 0);
    CHECK(kui_js_eval(js, "localStorage.removeItem('theme'); localStorage.getItem('theme')",
                      "storage.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "null") == 0);

    CHECK(kui_js_eval(js,
        "const all = document.querySelectorAll('button');\n"
        "all.length + ':' + (document.body ? document.body.tagName : 'none')\n",
        "queryall.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "2:body") == 0);

    CHECK(kui_js_eval(js, "console.log('hello', 3)", "console.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_console(js), "hello 3") == 0);

    KuiDomNode *delegate_target = kui_dom_element(dom, "span");
    kui_dom_set_attribute(dom, delegate_target, "id", "delegate");
    kui_dom_append(dom, body, delegate_target);
    CHECK(kui_js_eval(js,
        "const delegated = [];\n"
        "document.addEventListener('click', (event) => delegated.push('doc:' + event.target.id));\n"
        "window.addEventListener('click', () => delegated.push('window'));\n"
        "delegated\n", "delegate.js", error, sizeof(error)));
    CHECK(kui_js_dispatch(js, delegate_target, "click"));
    CHECK(kui_js_eval(js, "delegated.join(',')", "delegate.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "doc:delegate,window") == 0);

    CHECK(kui_js_eval(js,
        "let promised = 0;\n"
        "Promise.resolve(5).then((value) => { promised = value; });\n"
        "promised\n", "promise.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "0") == 0);
    CHECK(kui_js_eval(js, "promised", "promise.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "5") == 0);

    CHECK(kui_js_eval(js,
        "let micro = 0; queueMicrotask(() => { micro = 7; }); micro\n",
        "micro.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "0") == 0);
    CHECK(kui_js_eval(js, "micro", "micro.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "7") == 0);

    CHECK(kui_js_eval(js,
        "const host = document.createElement('div');\n"
        "host.innerHTML = '<p class=\"x\">Hello <b>world</b></p><span>!</span>';\n"
        "host.querySelector('b').textContent + ':' + host.querySelectorAll('span').length\n",
        "html.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "world:1") == 0);
    CHECK(kui_js_eval(js, "host.innerHTML.indexOf('<b>world</b>') >= 0", "html.js", error, sizeof(error)));
    CHECK(kui_js_eval(js, "host.innerHTML = '<p data-x=\"1\" title=\"hello\">y</p>'; host.innerHTML.indexOf('data-x=\"1\"') >= 0 && host.innerHTML.indexOf('title=\"hello\"') >= 0",
                      "html-attrs.js", error, sizeof(error)));
    CHECK(kui_js_eval(js, "host.innerHTML = '<p title=\"a &amp; b\">x &lt; y &#65;</p>'; "
                          "host.querySelector('p').getAttribute('title') === 'a & b' && "
                          "host.querySelector('p').textContent === 'x < y A'",
                      "html-entities.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "true") == 0);

    CHECK(kui_js_eval_simple(js,
        "const taskOrder = []; let savedTime; const argument = {};"
        "setTimeout(function(obj, value) {"
        "  taskOrder.push(obj === argument && value === 7 && arguments.length === 2 && this === window);"
        "  queueMicrotask(() => taskOrder.push('micro'));"
        "  setTimeout(() => taskOrder.push('nested'), 0);"
        "}, 0, argument, 7);"
        "setTimeout(function() {taskOrder.push('second' + arguments.length)}, 0);"
        "requestAnimationFrame(t => { taskOrder.push('frame'); savedTime = t;"
        "  requestAnimationFrame(u => taskOrder.push(u > t ? 'next' : 'same')); });"
        "const cancelled = requestAnimationFrame(() => taskOrder.push('cancelled'));"
        "cancelAnimationFrame(cancelled);"
        "requestAnimationFrame(t => taskOrder.push(savedTime === t));"));
    kui_js_tick(js, 1000.0 / 144);
    CHECK(kui_js_eval_simple(js, "taskOrder.join(',')"));
    CHECK(strcmp(kui_js_result(js), "true,micro,second0,frame,true") == 0);
    kui_js_tick(js, 1000.0 / 144);
    CHECK(kui_js_eval_simple(js, "taskOrder.join(',')"));
    CHECK(strcmp(kui_js_result(js), "true,micro,second0,frame,true,nested,next") == 0);
    CHECK(kui_js_eval_simple(js,
        "let intervalRuns = 0; const zeroInterval = setInterval(() => {"
        "  if (++intervalRuns === 2) {clearInterval(zeroInterval);"
        "    setTimeout(() => intervalRuns += 10, 0);}}, 0);"));
    kui_js_tick(js, 1);
    CHECK(kui_js_eval_int(js, "intervalRuns", -1) == 1);
    kui_js_tick(js, 1);
    CHECK(kui_js_eval_int(js, "intervalRuns", -1) == 2);
    kui_js_tick(js, 1);
    CHECK(kui_js_eval_int(js, "intervalRuns", -1) == 12);

    char storage_path[] = "/tmp/kui-js-storage-XXXXXX";
    int storage_fd = mkstemp(storage_path);
    CHECK(storage_fd >= 0);
    if (storage_fd >= 0) close(storage_fd);
    kui_js_set_storage_path(js, storage_path);
    CHECK(kui_js_eval(js, "localStorage.setItem('persist', 'yes')", "storage.js", error, sizeof(error)));
    KuiJs *second = kui_js_create(dom);
    kui_js_set_storage_path(second, storage_path);
    CHECK(second != NULL);
    CHECK(kui_js_eval(second, "localStorage.getItem('persist')", "storage.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(second), "yes") == 0);
    kui_js_destroy(second);
    unlink(storage_path);

    CHECK(kui_js_eval(js,
        "const params = new URLSearchParams('a=1&b=hello%20world');\n"
        "params.get('b') + ':' + params.has('a') + ':' + btoa('hi') + ':' + atob('aGk=')\n",
        "builtins.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "hello world:true:aGk=:hi") == 0);

    CHECK(kui_js_eval(js,
        "let intervalTicks = 0; const ticker = setInterval(() => { intervalTicks++; }, 10);\n",
        "interval.js", error, sizeof(error)));
    kui_js_tick(js, 15.0);
    kui_js_tick(js, 10.0);
    CHECK(kui_js_eval(js, "intervalTicks", "interval.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "2") == 0);
    CHECK(kui_js_eval(js, "clearInterval(ticker)", "interval.js", error, sizeof(error)));
    kui_js_tick(js, 50.0);
    CHECK(kui_js_eval(js, "intervalTicks", "interval.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "2") == 0);

    CHECK(kui_js_eval(js, "let rafTime = -1; requestAnimationFrame((time) => { rafTime = time; });",
                      "performance.js", error, sizeof(error)));
    kui_js_tick(js, 20.0);
    CHECK(kui_js_eval(js, "rafTime >= 20 && performance.now() >= 20", "performance.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "true") == 0);

    CHECK(kui_js_eval(js,
        "const classes = host.classList; classes.add('one'); classes.add('two');\n"
        "classes.toggle('one', false); classes.length + ':' + classes.item(0) + ':' + classes.contains('one')\n",
        "classlist.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "1:two:false") == 0);

    CHECK(kui_js_eval(js,
        "host.style.backgroundColor = '#112233'; host.style.width = '120px';\n"
        "host.style.getPropertyValue('width') + ':' + host.style.backgroundColor\n",
        "style.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "120px:#112233") == 0);

    CHECK(kui_js_eval(js,
        "const direct = document.querySelector('#delegate');\n"
        "direct.parentElement.tagName + ':' + direct.children.length + ':' +\n"
        "  document.documentElement.tagName + ':' + (direct.nextElementSibling !== null)\n",
        "traversal.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "body:0:html:false") == 0);

    CHECK(kui_js_eval(js,
        "host.setAttribute('data-x', '');\n"
        "if (!host.hasAttribute('data-x') || host.getAttribute('data-x') !== '') throw new Error('empty attribute');\n"
        "host.removeAttribute('data-x'); host.getAttribute('data-x') === null && !host.hasAttribute('data-x')\n",
        "attrs.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "true") == 0);

    CHECK(kui_js_eval(js,
        "const holder = document.createElement('span');\n"
        "holder.appendChild(document.createTextNode('hello'));\n"
        "holder.textContent\n", "textnode.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "hello") == 0);

    kui_js_set_viewport(js, 1280, 900, 2.0);
    CHECK(kui_js_eval(js, "let idle = -1; requestIdleCallback(() => { idle = 1; }); innerWidth + ':' + innerHeight + ':' + devicePixelRatio + ':' + navigator.userAgent;",
                      "viewport.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "1280:900:2:Kestrel") == 0);
    CHECK(kui_js_eval(js, "__kui_clipboard_write('clip') && __kui_clipboard_read() === 'clip' && typeof navigator.clipboard.writeText === 'function' && typeof navigator.clipboard.readText === 'function'",
                      "clipboard.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "true") == 0);
    kui_js_tick(js, 2.0);
    CHECK(kui_js_eval(js, "idle", "viewport.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "1") == 0);

    CHECK(kui_js_eval(js,
        "let idleLeft = -1; requestIdleCallback(d => { idleLeft = d.timeRemaining(); }); 0",
        "idle-deadline.js", error, sizeof(error)));
    kui_js_tick(js, 2.0);
    CHECK(kui_js_eval(js, "idleLeft > 0 && idleLeft <= 8", "idle-deadline.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "true") == 0);

    CHECK(kui_js_eval(js,
        "direct.matches('span') && direct.closest('body') !== null &&\n"
        "  direct.closest('body').tagName\n",
        "matches.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "body") == 0);

    CHECK(kui_js_eval(js,
        "host.style.color = '#abcdef'; getComputedStyle(host).color\n",
        "computed.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "#abcdef") == 0);

    CHECK(kui_js_eval_simple(js,
        "outer.style.memo = 123; outer.classList.memo = 456;"
        "document.getElementById('outer').style === outer.style && outer.style.memo === 123 && "
        "outer.classList === document.querySelector('#outer').classList && outer.classList.memo === 456"));
    CHECK(strcmp(kui_js_result(js), "true") == 0);
    KuiJs *other_realm = kui_js_create(dom);
    CHECK(other_realm && kui_js_eval_simple(other_realm, "document.getElementById('outer').style.memo === undefined"));
    if (other_realm) CHECK(strcmp(kui_js_result(other_realm), "true") == 0);
    kui_js_destroy(other_realm);

    CHECK(kui_js_eval_simple(js,
        "(() => { const input = document.createElement('input'); document.body.appendChild(input);"
        "const log = []; input.addEventListener('focus', () => log.push('focus'));"
        "input.addEventListener('blur', () => log.push('blur')); input.focus();"
        "log.push(input.matches(':focus')); input.blur(); log.push(input.matches(':focus'));"
        "input.remove(); if (log.join(',') !== 'focus,true,blur,false') throw new Error(log.join(',')); })()"));
    CHECK(kui_js_eval(js, event_trace, "dom-events.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js),
        "winC1,docC1,cap2,bubble2,object,false,true,parent3,docB3,winB3,0,true,"
        "true,cap2,object,false,true,late2,stop/immediate,once,after") == 0);

    CHECK(kui_js_eval(js,
        "(() => {\n"
        "const parent = document.createElement('div'), child = document.createElement('section');\n"
        "parent.appendChild(child); document.body.appendChild(parent);\n"
        "const log = [];\n"
        "parent.addEventListener('ping', e => log.push('parent:' + e.eventPhase + ':' + (e.target === child)));\n"
        "child.addEventListener('ping', e => log.push('child:' + e.eventPhase + ':' + (e.currentTarget === child)));\n"
        "const first = child.dispatchEvent(new Event('ping', {bubbles: true}));\n"
        "const second = child.dispatchEvent(new Event('ping'));\n"
        "parent.remove();\n"
        "return [first, second, log.join(',')].join('|');\n"
        "})()\n",
        "dispatch-element.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "true|true|child:2:true,parent:3:true,child:2:true") == 0);

    CHECK(kui_js_eval(js,
        "(() => {\n"
        "const button = document.createElement('button'); document.body.appendChild(button);\n"
        "const seen = [];\n"
        "button.addEventListener('save', e => { seen.push(String(e.detail && e.detail.id)); e.preventDefault(); });\n"
        "const plain = new Event('save'); plain.preventDefault();\n"
        "const cancelable = new CustomEvent('save', {cancelable: true, detail: {id: 7}});\n"
        "const plainResult = button.dispatchEvent(plain);\n"
        "const cancelResult = button.dispatchEvent(cancelable);\n"
        "button.remove();\n"
        "return [seen.join(','), plainResult, cancelResult, cancelable.defaultPrevented, plain.defaultPrevented, new CustomEvent('x').detail === null].join(':');\n"
        "})()\n",
        "dispatch-cancel.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "undefined,7:true:false:true:false:true") == 0);

    CHECK(kui_js_eval(js,
        "(() => {\n"
        "const readyLog = [];\n"
        "const onWindow = e => readyLog.push('window:' + e.eventPhase + ':' + (e.target === window));\n"
        "const onDocument = e => readyLog.push('document:' + e.eventPhase + ':' + (e.target === document));\n"
        "window.addEventListener('ready', onWindow); document.addEventListener('ready', onDocument);\n"
        "const docResult = document.dispatchEvent(new Event('ready', {bubbles: true}));\n"
        "const winResult = window.dispatchEvent(new Event('ready'));\n"
        "window.removeEventListener('ready', onWindow); document.removeEventListener('ready', onDocument);\n"
        "return [docResult, winResult, readyLog.join(',')].join('|');\n"
        "})()\n",
        "dispatch-global.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "true|true|document:2:true,window:3:false,window:2:true") == 0);

    CHECK(kui_js_eval(js,
        "(() => {\n"
        "const guard = document.createElement('button'), log = [];\n"
        "try { guard.dispatchEvent({type: 'ping'}); } catch (e) { log.push(e instanceof TypeError); }\n"
        "const loop = new Event('loop');\n"
        "guard.addEventListener('loop', () => { try { guard.dispatchEvent(loop); } catch (e) { log.push(e.name); } });\n"
        "guard.dispatchEvent(loop);\n"
        "try { new Event(); } catch (e) { log.push(e.name); }\n"
        "return log.join(',');\n"
        "})()\n",
        "dispatch-guard.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "true,InvalidStateError,TypeError") == 0);

    CHECK(kui_js_eval(js,
        "(() => {\n"
        "class Store extends EventTarget { set(value) { return this.dispatchEvent(new CustomEvent('change', {detail: value})); } }\n"
        "const store = new Store(), values = [];\n"
        "const onChange = e => values.push(e.detail + ':' + (e.currentTarget === store));\n"
        "store.addEventListener('change', onChange);\n"
        "store.set(1); store.removeEventListener('change', onChange); store.set(2);\n"
        "store.addEventListener('change', e => values.push('once:' + e.detail), {once: true});\n"
        "store.set(3); store.set(4);\n"
        "return values.join(',') + '|' + (store instanceof EventTarget);\n"
        "})()\n",
        "dispatch-target.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "1:true,once:3|true") == 0);

    CHECK(kui_js_eval(js,
        "(() => {\n"
        "const log = [], clicker = document.createElement('button');\n"
        "clicker.addEventListener('click', e => { log.push(e instanceof Event, e.cancelable, e.isTrusted); e.preventDefault(); log.push(e.defaultPrevented); });\n"
        "const field = document.createElement('input'); document.body.appendChild(field);\n"
        "field.addEventListener('focus', e => { e.preventDefault(); log.push('focus:' + e.cancelable + ':' + e.defaultPrevented); });\n"
        "clicker.click(); field.focus(); field.remove();\n"
        "return log.join(',');\n"
        "})()\n",
        "dispatch-native.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "true,true,true,true,focus:false:false") == 0);

    CHECK(kui_js_eval(js,
        "(() => {\n"
        "const target = new EventTarget(), log = [];\n"
        "target.addEventListener('fail', () => { throw new Error('listener failed'); });\n"
        "target.addEventListener('fail', () => log.push('after'));\n"
        "const result = target.dispatchEvent(new Event('fail'));\n"
        "return log.join(',') + ':' + result;\n"
        "})()\n",
        "dispatch-throw.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "after:true") == 0);

    CHECK(kui_js_eval(js,
        "(() => { try { document.createElement('i').addEventListener('x'.repeat(70), () => {}); return 'none'; }\n"
        "  catch (e) { return e.name; } })()\n",
        "dispatch-name.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "RangeError") == 0);

    CHECK(kui_js_eval(js,
        "(() => {\n"
        "const chain = [], outerEl = document.querySelector('#outer'), innerEl = document.querySelector('#inner');\n"
        "outerEl.addEventListener('chain-ping', () => chain.push('outer'));\n"
        "innerEl.addEventListener('chain-ping', e => { chain.push('inner'); e.stopPropagation(); });\n"
        "innerEl.dispatchEvent(new Event('chain-ping', {bubbles: true}));\n"
        "return chain.join(',');\n"
        "})()\n",
        "dispatch-chain.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "inner") == 0);

    CHECK(kui_js_eval(js, move_trace, "dom-move.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js),
        "true,true,true,true,true,true,true,true,true,true,42,NotFoundError,NotFoundError,"
        "HierarchyRequestError,true,true,TypeError,true,0,true,1") == 0);

    CHECK(kui_js_eval(js,
        "(() => { const h = new Headers([['Content-Type', 'text/plain'], ['x-a', '1']]);\n"
        "h.append('X-A', '2'); const seen = []; h.forEach((v, k) => seen.push(k + '=' + v));\n"
        "let bad = 'none'; try { new Headers([['bad name', 'x']]); } catch (e) { bad = e.name; }\n"
        "return [h.get('x-a'), h.has('CONTENT-TYPE'), seen.join('|'), bad].join(';'); })()\n",
        "headers.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "1, 2;true;content-type=text/plain|x-a=1, 2;TypeError") == 0);

    CHECK(kui_js_eval(js,
        "(() => { const text = 'h\\u00e9llo \\u20ac \\ud83d\\ude00';\n"
        "const bytes = new TextEncoder().encode(text); const back = new TextDecoder().decode(bytes);\n"
        "const lone = new TextDecoder().decode(new Uint8Array([0x61, 0xff, 0x62]));\n"
        "const d = new TextDecoder(); const first = d.decode(new Uint8Array([0xe2, 0x82]), {stream: true});\n"
        "const second = d.decode(new Uint8Array([0xac]));\n"
        "let fatal = 'none'; try { new TextDecoder('utf-8', {fatal: true}).decode(new Uint8Array([0xc3])); }\n"
        "catch (e) { fatal = e.name; }\n"
        "return [bytes.length, back === text, lone.length, lone.charCodeAt(1), first.length,\n"
        "  second.charCodeAt(0), fatal].join(';'); })()\n",
        "codecs.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "15;true;3;65533;0;8364;TypeError") == 0);

    CHECK(kui_js_eval(js,
        "globalThis.out = [];\n"
        "fetch('data:text/plain;charset=utf-8,hi%20there').then(r => r.text()).then(t => out.push('text:' + t));\n"
        "fetch('data:application/json;base64,eyJhIjoxfQ==').then(r => r.json()).then(j => out.push('json:' + j.a));\n"
        "fetch('data:,one%2Ctwo').then(r => r.arrayBuffer()).then(b => out.push('bytes:' + b.byteLength));\n"
        "const ac = new AbortController(); ac.abort();\n"
        "fetch('data:,x', {signal: ac.signal}).catch(e => out.push('abort:' + e.name));\n"
        "fetch('https://example.com/').catch(e => out.push('https:' + e.name));\n"
        "'started'\n",
        "fetch-data.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "started") == 0);
    /* The https refusal settles on a network thread: wait for it in real time, up to 2 s, so a
     * loaded machine does not race the check. */
    for (int i = 0; i < 400; i++) {
        pump(js, 1);
        if (kui_js_eval_int(js, "out.length", -1) >= 5) break;
        usleep(5000);
    }
    CHECK(kui_js_eval(js, "out.slice().sort().join('|')", "fetch-data-read.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "abort:AbortError|bytes:7|https:TypeError|json:1|text:hi there") == 0);

    CHECK(kui_js_eval(js,
        "globalThis.xhr = 'none';\n"
        "const x = new XMLHttpRequest(); x.open('GET', 'data:text/plain,xhr%20ok');\n"
        "x.onload = () => { xhr = x.status + ':' + x.responseText + ':' + x.readyState; };\n"
        "x.onerror = () => { xhr = 'error'; };\n"
        "x.send(); 'sent'\n",
        "xhr.js", error, sizeof(error)));
    pump(js, 3);
    CHECK(kui_js_eval(js, "xhr", "xhr-read.js", error, sizeof(error)));
    if (strcmp(kui_js_result(js), "200:xhr ok:4") != 0) fprintf(stderr, "xhr result: %s\n", kui_js_result(js));
    CHECK(strcmp(kui_js_result(js), "200:xhr ok:4") == 0);

    CHECK(kui_js_eval(js,
        "(() => { const r = new Response('abc', {status: 201, headers: {'X-Y': 'z'}});\n"
        "return [r.status, r.ok, r.headers.get('x-y'), r.bodyUsed, new Request('data:,q').method].join(';'); })()\n",
        "response.js", error, sizeof(error)));
    CHECK(strcmp(kui_js_result(js), "201;true;z;false;GET") == 0);

    CHECK(!kui_js_eval(js, "throw new Error('boom')", "error.js", error, sizeof(error)));
    CHECK(strstr(error, "boom") != NULL);

    kui_js_set_step_budget(js, 10000);
    CHECK(!kui_js_eval(js, "while (true) {}", "loop.js", error, sizeof(error)));
    CHECK(strstr(error, "budget") != NULL);

    /* A fresh context has no fetch natives, and its first use installs them. A value the page
     * assigns before that first use survives the install. */
    KuiJs *lazy = kui_js_create(dom);
    CHECK(lazy != NULL);
    if (lazy != NULL) {
        CHECK(kui_js_eval(lazy,
            "(() => {\n"
            "const hidden = typeof __kui_fetch_start;\n"
            "const before = typeof Object.getOwnPropertyDescriptor(globalThis, 'fetch').get;\n"
            "globalThis.AbortSignal = 'page';\n"
            "const headers = typeof Headers;\n"
            "return [hidden, before, AbortSignal, headers, typeof fetch,\n"
            "  'value' in Object.getOwnPropertyDescriptor(globalThis, 'fetch')].join(';');\n"
            "})()\n",
            "fetch-lazy.js", error, sizeof(error)));
        CHECK(strcmp(kui_js_result(lazy), "undefined;function;page;function;function;true") == 0);
        kui_js_destroy(lazy);
    }

    kui_js_destroy(js);
    kui_dom_destroy(dom);
    if (failures != 0) return 1;
    printf("dom js tests passed\n");
    return 0;
}
