#ifndef SC_MEMVIZ_H
#define SC_MEMVIZ_H

/*
 * sc_memviz.h
 * Record every allocation and look at it as a picture.
 *
 * @sc_version 2.0.1
 *
 *   int main(void) {
 *       sc_memviz_start(100000);               // remember this many events
 *       run();
 *       sc_memviz_write_html("memory.html");   // open it in a browser
 *       sc_memviz_write_csv("memory.csv");     // or use it in a spreadsheet
 *       sc_memviz_close();
 *   }
 *
 * The page shows for the heap, and for each arena and pool, how much memory was
 * in use over time, where each block was and how long it lived, and which lines
 * of the program allocated how much. It needs no other files.
 *
 * Define SC_MEMVIZ for the whole program, in every file:
 *   target_compile_definitions(my_app PRIVATE SC_MEMVIZ)
 * Without it, nothing is recorded, nothing is slower, and the functions below do
 * nothing and return -1 or 0.
 *
 * Recorded are ALLOC, SC_ALLOC and everything built on them: strings, vectors,
 * maps and so on, and also sc_arena_alloc() and sc_pool_alloc(), but without a
 * line number. Calls of malloc() are not. The memory that an arena gets from the
 * heap shows up there as well, as one block.
 *
 * If there are more events than fit, the oldest are overwritten. All functions
 * are thread-safe.
 */

#include "sc_platform.h"   /* first: it selects the system's feature set */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef SC_MEMVIZ

#include "sc_sync.h"

typedef enum { _SC_MEMVIZ_ALLOC, _SC_MEMVIZ_FREE, _SC_MEMVIZ_RESET } _sc_memviz_kind_t;

typedef struct {
    uint64_t    time_us;
    const void *owner;        /* the allocator; NULL is the heap */
    uintptr_t   block;
    size_t      size;         /* 0 if not known, when it is freed */
    const char *file;
    int         line;
    int         kind;
    size_t      thread;
} _sc_memviz_event_t;

enum { _SC_MEMVIZ_NAMES = 32 };

typedef struct {
    _sc_mutex_t         lock;
    volatile int32_t    recording;
    _sc_memviz_event_t *events;
    size_t              capacity;
    uint64_t            total;             /* ever recorded */
    uint64_t            started_us;
    size_t              name_count;
    struct { const void *owner; char name[40]; } names[_SC_MEMVIZ_NAMES];
} _sc_memviz_state_t;

SC_SHARED _sc_memviz_state_t _sc_memviz = { .lock = _SC_MUTEX_INIT };

static inline uint64_t _sc_memviz_clock(void) {
#ifdef _WIN32
    LARGE_INTEGER now, per_second;
    (void)QueryPerformanceCounter(&now);
    (void)QueryPerformanceFrequency(&per_second);
    uint64_t n = (uint64_t)now.QuadPart, f = (uint64_t)per_second.QuadPart;
    return n / f * 1000000u + n % f * 1000000u / f;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
#endif
}

_SC_COLD_FUNCTION void _sc_memviz_record(_sc_memviz_kind_t kind, const void *owner, uintptr_t block,
                                         size_t size, const char *file, int line) {
    _sc_mutex_lock(&_sc_memviz.lock);
    if (_sc_memviz.recording) {
        _sc_memviz_event_t *e = &_sc_memviz.events[_sc_memviz.total++ % _sc_memviz.capacity];
        e->time_us = _sc_memviz_clock() - _sc_memviz.started_us;
        e->owner   = owner;
        e->block   = block;
        e->size    = size;
        e->file    = file ? file : "unknown";
        e->line    = line;
        e->kind    = (int)kind;
        e->thread  = _sc_thread_self();
    }
    _sc_mutex_unlock(&_sc_memviz.lock);
}
/* A block that was recorded as freed is still there, because it could not be resized.
 * Record it again as it was. */
_SC_COLD_FUNCTION void _sc_memviz_keep(const void *owner, uintptr_t block) {
    _sc_mutex_lock(&_sc_memviz.lock);
    uint64_t kept = _sc_memviz.total < _sc_memviz.capacity ? _sc_memviz.total : _sc_memviz.capacity;
    for (uint64_t i = 1; _sc_memviz.recording && i <= kept; i++) {
        _sc_memviz_event_t e = _sc_memviz.events[(_sc_memviz.total - i) % _sc_memviz.capacity];
        if (e.kind != (int)_SC_MEMVIZ_ALLOC || e.block != block || e.owner != owner) continue;
        e.time_us = _sc_memviz_clock() - _sc_memviz.started_us;
        _sc_memviz.events[_sc_memviz.total++ % _sc_memviz.capacity] = e;
        break;
    }
    _sc_mutex_unlock(&_sc_memviz.lock);
}
/* Record new blocks after they were allocated and old ones before they are
 * freed. Otherwise another thread could get the same address in between. */
#define _SC_RECORD(kind, owner, block, size, file, line) \
    ((block) && _sc_atomic_load_i32(&_sc_memviz.recording) \
        ? _sc_memviz_record((kind), (owner), (uintptr_t)(block), (size), (file), (line)) : (void)0)
#define _SC_RECORD_ALLOC(owner, block, size, file, line) _SC_RECORD(_SC_MEMVIZ_ALLOC, owner, block, size, file, line)
#define _SC_RECORD_FREE(owner, block, size, file, line)  _SC_RECORD(_SC_MEMVIZ_FREE, owner, block, size, file, line)
#define _SC_RECORD_RESET(owner)                          _SC_RECORD(_SC_MEMVIZ_RESET, owner, owner, 0, NULL, 0)

/* Forget everything and begin to record. 0 on success, -1 if out of memory. An
 * event takes about 64 bytes, and a block has two of them. */
static inline int sc_memviz_start(size_t max_events) {
    size_t bytes;
    if (max_events == 0 || sc_size_mul(max_events, sizeof(_sc_memviz_event_t), &bytes) != 0) return -1;
    _sc_memviz_event_t *events = (_sc_memviz_event_t*)SC_RAW_MALLOC(bytes), *old;
    if (!events) return -1;
    _sc_mutex_lock(&_sc_memviz.lock);
    old = _sc_memviz.events;
    _sc_memviz.events     = events;
    _sc_memviz.capacity   = max_events;
    _sc_memviz.total      = 0;
    _sc_memviz.started_us = _sc_memviz_clock();
    _sc_atomic_store_i32(&_sc_memviz.recording, 1);
    _sc_mutex_unlock(&_sc_memviz.lock);
    SC_RAW_FREE(old);
    return 0;
}

/* Stop recording. What was recorded can still be written. */
static inline void sc_memviz_stop(void) {
    _sc_mutex_lock(&_sc_memviz.lock);
    _sc_atomic_store_i32(&_sc_memviz.recording, 0);
    _sc_mutex_unlock(&_sc_memviz.lock);
}

/* Stop, and free the memory of the recorder. */
static inline void sc_memviz_close(void) {
    _sc_mutex_lock(&_sc_memviz.lock);
    _sc_memviz_event_t *old = _sc_memviz.events;
    _sc_atomic_store_i32(&_sc_memviz.recording, 0);
    _sc_memviz.events     = NULL;
    _sc_memviz.capacity   = 0;
    _sc_memviz.total      = 0;
    _sc_memviz.name_count = 0;
    _sc_mutex_unlock(&_sc_memviz.lock);
    SC_RAW_FREE(old);
}

/* What to call an arena or pool, such as sc_memviz_name(&arena, "level data").
 * Otherwise they are numbered. Up to 32 names with 39 characters. */
static inline void sc_memviz_name(const void *arena_or_pool, const char *name) {
    size_t i = 0;
    _sc_mutex_lock(&_sc_memviz.lock);
    while (i < _sc_memviz.name_count && _sc_memviz.names[i].owner != arena_or_pool) i++;
    if (i < _SC_MEMVIZ_NAMES) {
        _sc_memviz.names[i].owner = arena_or_pool;
        (void)snprintf(_sc_memviz.names[i].name, sizeof _sc_memviz.names[i].name, "%s", name ? name : "");
        if (i == _sc_memviz.name_count) _sc_memviz.name_count++;
    }
    _sc_mutex_unlock(&_sc_memviz.lock);
}

/* Events that can be written now, and events that were overwritten. */
static inline size_t sc_memviz_count(void) {
    _sc_mutex_lock(&_sc_memviz.lock);
    size_t n = _sc_memviz.total < _sc_memviz.capacity ? (size_t)_sc_memviz.total : _sc_memviz.capacity;
    _sc_mutex_unlock(&_sc_memviz.lock);
    return n;
}
static inline size_t sc_memviz_lost(void) {
    _sc_mutex_lock(&_sc_memviz.lock);
    size_t n = _sc_memviz.total > _sc_memviz.capacity ? (size_t)_sc_memviz.total - _sc_memviz.capacity : 0;
    _sc_mutex_unlock(&_sc_memviz.lock);
    return n;
}

/* ---- writing ------------------------------------------------------------ */

/* Lock held. The name that was given to an allocator, or NULL. */
static inline const char *_sc_memviz_name_of(const void *owner) {
    for (size_t i = 0; i < _sc_memviz.name_count; i++)
        if (_sc_memviz.names[i].owner == owner) return _sc_memviz.names[i].name;
    return NULL;
}

static inline void _sc_memviz_csv_text(FILE *f, const char *s) {
    (void)fputc('"', f);
    for (; *s; s++) {
        if (*s == '"') (void)fputc('"', f);
        (void)fputc(*s, f);
    }
    (void)fputc('"', f);
}

/* For a string in a script: it must not end the string or the script. */
static inline void _sc_memviz_js_text(FILE *f, const char *s) {
    (void)fputc('"', f);
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c < 0x20 || c == '"' || c == '\\' || c == '<') fprintf(f, "\\u%04x", c);
        else (void)fputc(c, f);
    }
    (void)fputc('"', f);
}

static inline void _sc_memviz_csv(FILE *f, size_t first, size_t count) {
    static const char *const kinds[] = { "alloc", "free", "reset" };
    (void)fputs("time_us,event,address,bytes,allocator,file,line,thread\n", f);
    for (size_t i = 0; i < count; i++) {
        const _sc_memviz_event_t *e = &_sc_memviz.events[(first + i) % _sc_memviz.capacity];
        const char *name = e->owner ? _sc_memviz_name_of(e->owner) : "heap";
        fprintf(f, "%llu,%s,0x%llx,%llu,", (unsigned long long)e->time_us, kinds[e->kind],
                (unsigned long long)e->block, (unsigned long long)e->size);
        if (name) _sc_memviz_csv_text(f, name);
        else      fprintf(f, "0x%llx", (unsigned long long)(uintptr_t)e->owner);
        (void)fputc(',', f);
        _sc_memviz_csv_text(f, e->file);
        fprintf(f, ",%d,%llu\n", e->line, (unsigned long long)e->thread);
    }
}

static inline void _sc_memviz_html(FILE *f, size_t first, size_t count) {
    enum { FILES = 512 };
    /* Each source file that includes a header has its own copy of the header's name.
     * `seen` are the copies, `files` the different names. Number 0 is for the rest. */
    const char *seen[FILES], *files[FILES];
    size_t      number[FILES], seen_count = 0, file_count = 0, lost = (size_t)(_sc_memviz.total - count);
    (void)fputs("<!DOCTYPE html>\n<html lang=\"en\"><head><meta charset=\"utf-8\">"
                "<meta name=\"viewport\" content=\"width=device-width\"><title>Memory map</title>\n<style>\n", f);
    (void)fputs(
          "body{margin:0;background:var(--page);color:var(--ink);font:14px/1.5 system-ui,sans-serif}\n"
          ".viz-root{color-scheme:light;--page:#f6f6f6;--card:#ffffff;--ink:#191919;--ink2:#666666;--rule:#e4e4e4;--s1:#257de0;--s2:#f47230}\n"
          "@media(prefers-color-scheme:dark){.viz-root{color-scheme:dark;--page:#111111;--card:#191919;--ink:#efefef;--ink2:#9c9c9c;--rule:#333333;--s1:#338ced;--s2:#e76624}}\n"
          "main{max-width:1000px;margin:0 auto;padding:24px 16px}\n"
          "h1{font-size:24px;margin:0}h2{font-size:16px;margin:0}p{margin:4px 0 12px;color:var(--ink2)}\n"
          "section{background:var(--card);border-radius:8px;padding:16px;margin:16px 0;overflow-x:auto}\n"
          "svg{display:block;width:100%;min-width:640px}svg text{fill:var(--ink2);font-size:12px}\n"
          ".grid{stroke:var(--rule)}.line{fill:none;stroke:var(--s1);stroke-width:2;stroke-linejoin:round}.dense{stroke-width:.5}\n"
          ".area{fill:var(--s1);opacity:.1}.mark{fill:none;stroke:var(--ink);stroke-width:2}\n"
          ".key{display:inline-block;width:12px;height:12px;border-radius:2px;margin:0 6px 0 16px;vertical-align:-1px}\n"
          ".key.freed{background:var(--s1);margin-left:0}.key.live{background:var(--s2)}\n"
          "table{border-collapse:collapse;width:100%}th,td{text-align:right;padding:4px 8px;border-bottom:1px solid var(--rule)}\n"
          "th{color:var(--ink2);font-weight:500}td{font-variant-numeric:tabular-nums}th:first-child,td:first-child,th:nth-child(2),td:nth-child(2){text-align:left}\n"
          "#tip{position:fixed;pointer-events:none;background:var(--card);border:1px solid var(--rule);border-radius:6px;padding:6px 10px;box-shadow:0 2px 8px #0003;color:var(--ink2)}\n"
          "#tip b{display:block;color:var(--ink)}\n", f);
    (void)fputs("</style></head>\n<body class=\"viz-root\"><main><h1>Memory map</h1><p id=\"sum\"></p>"
                "<div id=\"out\"></div></main><div id=\"tip\" hidden></div>\n<script>\n'use strict';\nconst names={", f);
    for (size_t i = 0; i < _sc_memviz.name_count; i++) {
        fprintf(f, "%s\"%llu\":", i ? "," : "", (unsigned long long)(uintptr_t)_sc_memviz.names[i].owner);
        _sc_memviz_js_text(f, _sc_memviz.names[i].name);
    }
    /* time, kind, address, bytes, allocator, file, line, thread */
    fprintf(f, "},lost=%llu,E=[\n", (unsigned long long)lost);
    for (size_t i = 0; i < count; i++) {
        const _sc_memviz_event_t *e = &_sc_memviz.events[(first + i) % _sc_memviz.capacity];
        size_t at = 0;
        while (at < seen_count && seen[at] != e->file) at++;
        if (at == seen_count && at < FILES) {
            size_t same = 0;
            while (same < file_count && strcmp(files[same], e->file) != 0) same++;
            if (same == file_count) files[file_count++] = e->file;
            seen[seen_count++] = e->file;
            number[at]         = same + 1;
        }
        fprintf(f, "[%llu,%d,%llu,%llu,%llu,%u,%d,%llu],\n", (unsigned long long)e->time_us, e->kind,
                (unsigned long long)e->block, (unsigned long long)e->size,
                (unsigned long long)(uintptr_t)e->owner, (unsigned)(at < FILES ? number[at] : 0), e->line, (unsigned long long)e->thread);
    }
    (void)fputs("],files=[\"more files\"", f);
    for (size_t i = 0; i < file_count; i++) {
        (void)fputc(',', f);
        _sc_memviz_js_text(f, files[i]);
    }
    (void)fputs("];\n", f);
    (void)fputs(
          "const NS='http://www.w3.org/2000/svg',W=960,L=72,R=12,X=W-L-R,out=document.getElementById('out'),tip=document.getElementById('tip');\n"
          "function el(p,t,a,s){const e=t==='svg'||p.namespaceURI===NS?document.createElementNS(NS,t):document.createElement(t);\n"
          "for(const k in a||{})e.setAttribute(k,a[k]);if(s!==undefined)e.textContent=s;p.appendChild(e);return e}\n"
          "const num=n=>n.toLocaleString('en-US'),unit=(n,d,u)=>num(+(n/d).toFixed(n/d<10?1:0))+' '+u;\n"
          "const bytes=n=>n<1024?num(n)+' bytes':n<1048576?unit(n,1024,'KB'):unit(n,1048576,'MB');\n"
          "const time=t=>t===0?'0':t<1000?num(t)+' \\u00b5s':t<1e6?unit(t,1e3,'ms'):unit(t,1e6,'s');\n"
          "const many=(n,w)=>num(n)+' '+w+(n===1?'':'s');\n"
          "const where=b=>b.l?files[b.f]+':'+b.l:files[b.f];\n"
          "function show(ev,lines){tip.textContent='';lines.forEach((s,i)=>el(tip,i?'div':'b',{},s));tip.hidden=false;\n"
          "const r=tip.getBoundingClientRect();tip.style.left=Math.min(ev.clientX+14,innerWidth-r.width-8)+'px';\n"
          "tip.style.top=Math.max(8,ev.clientY-r.height-10)+'px'}\n"
          "const hide=()=>{tip.hidden=true};\n"
          "/* Replay the events: what was allocated when? */\n"
          "const owners=new Map(),T=Math.max(1,...E.slice(-1).map(e=>e[0]));\n"
          "function owner(id){let o=owners.get(id);if(!o){o={id,live:new Map(),blocks:[],curve:[[0,0,0]],bytes:0,peak:0,peakAt:0,\n"
          "name:id?names[id]||'Allocator '+(owners.size+(owners.has(0)?0:1)):'Heap'};owners.set(id,o)}return o}\n"
          "function end(o,b,t){b.t1=t;o.live.delete(b.a);o.bytes-=b.n}\n"
          "for(const[t,k,a,n,id,f,l,th]of E){const o=owner(id),old=o.live.get(a);\n"
          "if(k===0){if(old)end(o,old,t);const b={a,n,t0:t,f,l,th,o};o.live.set(a,b);o.blocks.push(b);o.bytes+=n}\n"
          "else if(k===1){if(old)end(o,old,t)}else for(const b of[...o.live.values()])end(o,b,t);\n"
          "if(o.bytes>o.peak){o.peak=o.bytes;o.peakAt=t}o.curve.push([t,o.bytes,o.live.size])}\n"
          "const all=[...owners.values()].filter(o=>o.blocks.length).sort((a,b)=>b.peak-a.peak),x=t=>L+t/T*X;\n"
          "document.getElementById('sum').textContent=many(E.length,'event')+' in '+time(T)+\n"
          "(lost?'. '+num(lost)+' older ones were overwritten, so blocks from before that are missing.':'.');\n"
          "function step(max,count,base){let s=1;while(max/s>count)s*=base;return s}\n"
          "function timeAxis(g,y){let s=1;for(const m of[1,2,5])for(let p=1;p<1e13;p*=10)if(T/(m*p)<=8&&(s===1||m*p<s))s=m*p;\n"
          "for(let t=0;t<=T;t+=s)el(g,'text',{x:x(t),y:y+16,'text-anchor':t?'middle':'start'},time(t))}\n", f);
    (void)fputs(
          "function usage(card,o){const H=150,top=18,svg=el(card,'svg',{viewBox:`0 0 ${W} ${H+top+24}`,role:'img','aria-label':'Bytes in use over time'});\n"
          "const y=n=>top+H-n/(o.peak||1)*H,s=step(o.peak,4,2);\n"
          "for(let n=0;n<=o.peak;n+=s){el(svg,'line',{x1:L,x2:W-R,y1:y(n),y2:y(n),class:'grid'});\n"
          "el(svg,'text',{x:L-8,y:y(n)+4,'text-anchor':'end'},bytes(n))}\n"
          "/* Within one pixel column, draw only what widens the range. */\n"
          "let d=`M${L} ${y(0)}`,col=-1,lo=0,hi=0,last=0;\n"
          "for(const[t,n]of o.curve){const c=Math.round(x(t)*2);if(c!==col){d+=`V${y(last).toFixed(1)}H${c/2}`;col=c;lo=hi=last}\n"
          "if(n<lo||n>hi){d+=`V${y(n).toFixed(1)}`;lo=Math.min(lo,n);hi=Math.max(hi,n)}last=n}\n"
          "d+=`V${y(last).toFixed(1)}H${W-R}`;\n"
          "el(svg,'path',{d:d+`V${y(0)}Z`,class:'area'});el(svg,'path',{d,class:o.curve.length>4*X?'line dense':'line'});\n"
          "const px=x(o.peakAt);el(svg,'text',{x:Math.min(Math.max(px,L+50),W-R-50),y:top-6,'text-anchor':'middle'},'Peak: '+bytes(o.peak));\n"
          "timeAxis(svg,top+H);const hair=el(svg,'line',{y1:top,y2:top+H,class:'grid',visibility:'hidden'});\n"
          "const hit=el(svg,'rect',{x:L,y:top,width:X,height:H,fill:'transparent'});\n"
          "hit.onpointermove=ev=>{const r=hit.getBoundingClientRect(),t=(ev.clientX-r.left)/r.width*T;let a=0,b=o.curve.length-1;\n"
          "while(a<b){const m=(a+b+1)>>1;if(o.curve[m][0]<=t)a=m;else b=m-1}\n"
          "hair.setAttribute('x1',x(t));hair.setAttribute('x2',x(t));hair.setAttribute('visibility','visible');\n"
          "show(ev,[bytes(o.curve[a][1]),many(o.curve[a][2],'block'),'after '+time(Math.round(t))])};\n"
          "hit.onpointerleave=()=>{hide();hair.setAttribute('visibility','hidden')}}\n"
          "function map(card,o){const H=240,top=8,S=2;\n"
          "if(o.live.size){const p=el(card,'p');el(p,'span',{class:'key freed'});el(p,'span',{},'freed');el(p,'span',{class:'key live'});el(p,'span',{},'still allocated at the end')}\n"
          "const svg=el(card,'svg',{viewBox:`0 0 ${W} ${H+top+24}`,role:'img','aria-label':'Memory map: addresses over time'});\n"
          "/* Unused stretches of addresses are shortened. */\n"
          "const order=[...o.blocks].sort((a,b)=>a.a-b.a),parts=[];\n"
          "for(const b of order){const q=parts[parts.length-1];if(q&&b.a<=q.b)q.b=Math.max(q.b,b.a+b.n);else parts.push({a:b.a,b:b.a+b.n})}\n"
          "const used=parts.reduce((s,q)=>s+q.b-q.a,0),most=Math.max(1,used/Math.max(20,parts.length*4));let at=0;\n"
          "parts.forEach((q,i)=>{if(i)at+=Math.min(most,q.a-parts[i-1].b);q.at=at;at+=q.b-q.a});\n"
          "const total=Math.max(1,at);let i=0;\n"
          "for(const b of order){while(i+1<parts.length&&parts[i+1].a<=b.a)i++;\n"
          "const h=b.n/total*H,x0=b.t0/T*X,w=(b.t1===undefined?T:b.t1)/T*X-x0;\n"
          "b.y=H-(parts[i].at+b.a-parts[i].a+b.n)/total*H;b.h=Math.max(.5,h>3?h-1:h);b.x=x0;b.w=Math.max(.5,w>3?w-1:w)}\n"
          "/* There can be 100,000 blocks: too many elements, but not too many pixels. */\n"
          "const picture=el(svg,'image',{x:L,y:top,width:X,height:H});\n"
          "function draw(){const c=document.createElement('canvas'),g=c.getContext('2d'),css=getComputedStyle(document.body);c.width=X*S;c.height=H*S;g.scale(S,S);\n"
          "for(const left of[false,true]){g.fillStyle=css.getPropertyValue(left?'--s2':'--s1');for(const b of order)if((b.t1===undefined)===left)g.fillRect(b.x,b.y,b.w,b.h)}\n"
          "picture.setAttribute('href',c.toDataURL())}\n"
          "draw();matchMedia('(prefers-color-scheme: dark)').addEventListener('change',draw);\n"
          "const mark=el(svg,'rect',{class:'mark',visibility:'hidden'}),hit=el(svg,'rect',{x:L,y:top,width:X,height:H,fill:'transparent'});\n"
          "/* The nearest block, at most 4 pixels away. */\n"
          "hit.onpointermove=ev=>{const r=hit.getBoundingClientRect(),px=(ev.clientX-r.left)/r.width*X,py=(ev.clientY-r.top)/r.height*H;let best=null,d=4;\n"
          "for(const b of order){const e=Math.max(b.x-px,px-b.x-b.w,b.y-py,py-b.y-b.h,0);if(e<d){d=e;best=b}}\n"
          "if(!best){hit.onpointerleave();return}const b=best;\n"
          "for(const[k,v]of Object.entries({x:L+b.x,y:top+b.y,width:b.w,height:b.h,visibility:'visible'}))mark.setAttribute(k,v);\n", f);
    (void)fputs(
          "show(ev,[bytes(b.n),where(b),b.t1===undefined?'since '+time(b.t0):'for '+time(b.t1-b.t0)+', from '+time(b.t0),'at 0x'+b.a.toString(16)+', thread '+b.th])};\n"
          "hit.onpointerleave=()=>{hide();mark.setAttribute('visibility','hidden')};\n"
          "el(svg,'text',{x:L-8,y:top+12,'text-anchor':'end'},'high');el(svg,'text',{x:L-8,y:top+H/2+4,'text-anchor':'end'},'addresses');el(svg,'text',{x:L-8,y:top+H,'text-anchor':'end'},'low');\n"
          "el(svg,'line',{x1:L,x2:W-R,y1:top+H,y2:top+H,class:'grid'});timeAxis(svg,top+H)}\n", f);
    (void)fputs(
          "const CARDS=8;\n"
          "all.slice(0,CARDS).forEach(o=>{const c=el(out,'section');el(c,'h2',{},o.name);\n"
          "el(c,'p',{},many(o.blocks.length,'block')+' over time, '+(o.live.size?many(o.live.size,'block')+' ('+bytes(o.bytes)+') still allocated at the end':'all freed')+'.');\n"
          "usage(c,o);map(c,o)});\n"
          "if(all.length>CARDS)el(out,'p',{},many(all.length-CARDS,'smaller allocator')+' only in the table.');\n"
          "const sites=new Map();\n"
          "for(const o of all)for(const b of o.blocks){const k=o.id+' '+b.f+' '+b.l;let s=sites.get(k);\n"
          "if(!s)sites.set(k,s={at:where(b),by:o.name,n:0,sum:0,live:0,left:0});s.n++;s.sum+=b.n;if(b.t1===undefined){s.live++;s.left+=b.n}}\n"
          "const rows=[...sites.values()].sort((a,b)=>b.left-a.left||b.sum-a.sum),c=el(out,'section'),ROWS=200;\n"
          "el(c,'h2',{},'Where the memory was allocated');\n"
          "if(rows.length>ROWS)el(c,'p',{},`The first ${ROWS} of ${num(rows.length)} places.`);\n"
          "const table=el(c,'table'),head=el(el(table,'thead'),'tr'),body=el(table,'tbody');\n"
          "['Place','Allocator','Blocks','Bytes','Blocks left','Bytes left'].forEach(s=>el(head,'th',{},s));\n"
          "for(const s of rows.slice(0,ROWS)){const r=el(body,'tr');[s.at,s.by,num(s.n),num(s.sum),num(s.live),num(s.left)].forEach(v=>el(r,'td',{},v))}\n", f);
    (void)fputs("</script></body></html>\n", f);
}

static inline int _sc_memviz_write(const char *path, void (*write)(FILE*, size_t, size_t)) {
    int rc = -1;
    _sc_mutex_lock(&_sc_memviz.lock);
    FILE *f = path && _sc_memviz.events ? fopen(path, "w") : NULL;
    if (f) {
        int    full  = _sc_memviz.total > _sc_memviz.capacity;
        size_t count = full ? _sc_memviz.capacity : (size_t)_sc_memviz.total;
        write(f, full ? (size_t)(_sc_memviz.total % _sc_memviz.capacity) : 0, count);
        int failed = ferror(f);
        rc = fclose(f) == 0 && !failed ? 0 : -1;
    }
    _sc_mutex_unlock(&_sc_memviz.lock);
    return rc;
}

/* Write what was recorded so far. 0 on success, -1 if nothing was started or
 * the file could not be written. */
static inline int sc_memviz_write_csv(const char *path)  { return _sc_memviz_write(path, _sc_memviz_csv); }
static inline int sc_memviz_write_html(const char *path) { return _sc_memviz_write(path, _sc_memviz_html); }

#else /* !SC_MEMVIZ */

#define _SC_RECORD_ALLOC(owner, block, size, file, line) ((void)0)
#define _SC_RECORD_FREE(owner, block, size, file, line)  ((void)0)
#define _SC_RECORD_RESET(owner)                          ((void)0)

static inline int    sc_memviz_start(size_t max_events) { (void)max_events; return -1; }
static inline void   sc_memviz_stop(void)  { }
static inline void   sc_memviz_close(void) { }
static inline void   sc_memviz_name(const void *arena_or_pool, const char *name) { (void)arena_or_pool; (void)name; }
static inline size_t sc_memviz_count(void) { return 0; }
static inline size_t sc_memviz_lost(void)  { return 0; }
static inline int    sc_memviz_write_csv(const char *path)  { (void)path; return -1; }
static inline int    sc_memviz_write_html(const char *path) { (void)path; return -1; }

#endif /* SC_MEMVIZ */

#define SC_MEMVIZ_VERSION_MAJOR 2
#define SC_MEMVIZ_VERSION_MINOR 0
#define SC_MEMVIZ_VERSION_PATCH 1

#endif /* SC_MEMVIZ_H */
