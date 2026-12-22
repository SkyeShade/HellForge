/* SPDX-License-Identifier: GPL-3.0-only
 * Armory Filter 0.1.6. Only the draw callback touches images. A click belongs to a particular
 * slot, list generation, focus, layout and window, and the game thread checks them again. */
#include "armory_crown_rgba.h"
#define AF_BUTTON_BORDER 2.0f

typedef struct {
    uintptr_t hwnd;
    unsigned width, height;
} AfClient;

typedef struct {
    AfKey key;
    uint32_t mode;
    uint64_t revision, ui_sample;
    uint32_t focused;
} AfView;

typedef struct {
    AfView view;
    AfClient window;
    float left, top, right, bottom, scale;
} AfGeometry;

/* Pixel storage outlives every overlay visit. */
typedef struct {
    const unsigned char *rgba;
    uint32_t width, height;
    size_t byte_count;
} AfSkull;

typedef struct {
    AfView ready;
    AfGeometry shown, held, pending;
    float cue_elapsed;
    HfImage *emblems[2];
    AfSkull local_skull;
    unsigned char emblem_attempts[2];
    float emblem_wait[2];
    bool edge_seen, in_visit, cue_clock_live, unsupported;
} AfButton;

static AfClient AfWindow(void)
{
    HWND hwnd = GetForegroundWindow();
    DWORD pid = 0;
    RECT r;
    if (hwnd && GetWindowThreadProcessId(hwnd,&pid) && pid == GetCurrentProcessId() &&
        GetClientRect(hwnd,&r) && r.right > r.left && r.bottom > r.top)
        return (AfClient){(uintptr_t)hwnd,(unsigned)(r.right-r.left),(unsigned)(r.bottom-r.top)};
    return (AfClient){0};
}

static bool AfSameView(AfView a, AfView b)
{
    return a.key.generation && a.key.panel == b.key.panel && a.key.projection == b.key.projection &&
           a.key.generation == b.key.generation && a.key.slot == b.key.slot &&
           a.revision && a.revision == b.revision && a.mode == b.mode && a.focused && a.focused == b.focused;
}

static bool AfSameWindow(AfClient a, AfClient b)
{
    return a.hwnd && a.hwnd == b.hwnd && a.width == b.width && a.height == b.height;
}

static bool AfSameGeometry(AfGeometry a, AfGeometry b)
{
    return AfSameView(a.view, b.view) && AfSameWindow(a.window, b.window) &&
           a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom && a.scale == b.scale;
}

static void AfCancelPair(AfButton *b)
{
    b->held = b->pending = (AfGeometry){0};
}

static void AfVisit(AfButton *b, bool inside)
{
    if (b->in_visit != inside) {
        b->in_visit = inside;
        b->cue_elapsed = 0.0f;
        b->cue_clock_live = false;
    }
}

static void AfPublish(AfButton *b, AfView view)
{
    if (!AfSameView(b->ready, view)) {
        b->shown = (AfGeometry){0};
        AfCancelPair(b);
    }
    b->ready = view;
}

/* Only an accepted button action may carry its screen box across the focus change it caused.
 * The next draw still checks the physical window, layout, slot, revision and generation. */
static void AfPublishResult(AfButton *b, AfView view, uint32_t selected)
{
    if (selected && selected == view.focused && AfSameView(b->ready, b->shown.view)) {
        AfView old = b->shown.view;
        old.mode = view.mode;
        old.focused = view.focused;
        if (AfSameView(old, view)) {
            AfCancelPair(b);
            b->ready = b->shown.view = view;
            return;
        }
    }
    AfPublish(b, view);
}

static bool AfContains(AfGeometry g, const HfInput *i)
{
    return i->x >= g.left && i->x < g.right && i->y >= g.top && i->y < g.bottom;
}

static HfPoint AfRimPoint(HfPoint a, HfPoint z, float at, float length)
{
    const float t = at / length;
    return (HfPoint){a.x + (z.x - a.x)*t, a.y + (z.y - a.y)*t};
}

static void AfTrailSegment(const HfDraw *d, const HfPoint *corners, const float *edges, float a, float z, unsigned alpha)
{
    for (unsigned edge=0; edge<4; ++edge) {
        const float beg = a > edges[edge] ? a : edges[edge];
        const float end = z < edges[edge+1] ? z : edges[edge+1];
        if (end - beg <= .003f || !alpha) continue;
        const float units = edges[edge+1] - edges[edge];
        const HfPoint line[] = {
            AfRimPoint(corners[edge],corners[edge+1],beg-edges[edge],units),
            AfRimPoint(corners[edge],corners[edge+1],end-edges[edge],units)
        };
        d->lines(line,2,HF_RGBA(255,246,102,alpha),2.4f,0);
    }
}

static void AfRimTrail(AfButton *b, const HfDraw *d, AfGeometry g, float dt)
{
    if (!b->in_visit || !d->lines || b->cue_elapsed >= 1.25f) return;
    /* Present's first delta can include time before this control was visible. */
    if (b->cue_clock_live && dt > 0.0f) b->cue_elapsed += dt < .05f ? dt : .05f;
    b->cue_clock_live = true;
    if (b->cue_elapsed >= 1.25f) return;

    const float inset = AF_BUTTON_BORDER * .5f;
    const float l = g.left + inset, r = g.right - inset, t = g.top + inset, f = g.bottom - inset;
    const float w = r - l, h = f - t;
    const HfPoint corners[] = {{l,t},{r,t},{r,f},{l,f},{l,t}};
    const float edges[] = {0.0f,w,w+h,2*w+h,2*(w+h)};
    const float perimeter = edges[4], tail = perimeter*.16f;
    const float head = 3.0f + perimeter*(b->cue_elapsed/1.05f);
    /* Clip each fading segment to one edge. A tail beyond the end drains
       at the corner without starting a second lap. */
    enum { SEGMENTS = 12 };
    for (unsigned n=0; n<SEGMENTS; ++n) {
        const float u = (float)n / SEGMENTS, v = (float)(n+1) / SEGMENTS;
        const float a = head - tail + tail*u, z = head - tail + tail*v;
        const unsigned alpha = (unsigned)(255.0f*v*v);
        AfTrailSegment(d,corners,edges,a,z,alpha);
    }
}

static bool AfLayoutWidth(float width)
{
    return width > 1918 && width < 1922;
}

static bool AfDrawable(const HfDraw *d, AfClient w)
{
    return d && d->size >= offsetof(HfDraw, take_clicks) + sizeof d->take_clicks &&
        d->take_clicks && d->rect && d->text && w.hwnd && w.width >= 1280 && w.height >= 720 &&
        AfLayoutWidth(1080.0f * w.width / w.height) && AfLayoutWidth(d->width) && d->height == 1080 && d->pixels > 0;
}

static void AfReleaseImages(AfButton *b, const HfDraw *d)
{
    if (!d || d->size < offsetof(HfDraw, image_free) + sizeof d->image_free) return;
    for (unsigned n=0; n<2; ++n) {
        if (b->emblems[n] && d->image_free) d->image_free(b->emblems[n]);
        b->emblems[n] = NULL;
        b->emblem_attempts[n] = 0;
        b->emblem_wait[n] = 0.0f;
    }
}

static void AfMouse(AfButton *b, const HfInput *i, AfGeometry now)
{
    const bool press = (i->pressed & HF_MOUSE_LEFT) != 0;
    const bool release = (i->released & HF_MOUSE_LEFT) != 0;
    const bool down = (i->down & HF_MOUSE_LEFT) != 0;
    if (!AfSameGeometry(b->shown, now)) AfCancelPair(b);
    if (!press && !release && !down) { b->edge_seen = false; b->held = (AfGeometry){0}; }
    if (!AfSameGeometry(b->held, now) && b->held.view.key.generation) AfCancelPair(b);

    if (press && !b->edge_seen) {
        b->edge_seen = true;
        if (!b->pending.view.key.generation && AfSameGeometry(b->shown, now) && AfContains(now,i))
            b->held = now;
    }
    if (release && !down) b->edge_seen = false;
    if (release && b->held.view.key.generation) {
        if (AfSameGeometry(b->held, now) && AfContains(now, i)) b->pending = now;
        b->held = (AfGeometry){0};
    }
}

static void AfEmblem(AfButton *b, const HfDraw *d, bool modded, unsigned glyph, float dt)
{
    if (b->emblems[glyph] || b->emblem_attempts[glyph] >= 3 || (!modded && !b->local_skull.rgba) ||
        !d->image_create || !d->image || !d->image_free || !d->text_width) return;
    if (b->emblem_wait[glyph] > 0.0f) {
        if (!(dt > 0.0f)) return;
        b->emblem_wait[glyph] -= dt;
        if (b->emblem_wait[glyph] > 0.0f) return;
    }
    ++b->emblem_attempts[glyph];
    b->emblems[glyph] = modded ? d->image_create(CROWN_WIDTH,CROWN_HEIGHT,kCrownRgba) :
                                 d->image_create(b->local_skull.width,b->local_skull.height,b->local_skull.rgba);
    if (!b->emblems[glyph]) b->emblem_wait[glyph] = b->emblem_attempts[glyph] == 1 ? .25f : 1.0f;
}

static void AfCaption(AfButton *b, const HfDraw *d, AfGeometry now, HfColour ink, float dt)
{
    const bool modded = now.view.mode == HF_ARMORY_VIEW_MODDED;
    const char *label = now.view.mode == HF_ARMORY_VIEW_VANILLA ? "VANILLA WEAPONS" :
                        modded ? "MODDED WEAPONS" : "ALL";
    const bool filtered = modded || now.view.mode == HF_ARMORY_VIEW_VANILLA;
    const unsigned glyph = modded ? 1u : 0u;
    const float icon_width = modded ? 24.0f : 19.0f, icon_height = modded ? 17.0f : 19.0f;
    if (filtered) AfEmblem(b,d,modded,glyph,dt);
    const bool show_emblem = filtered && b->emblems[glyph] && d->image && d->text_width;
    const float x = (now.left + now.right) * .5f, y = (now.top + now.bottom) * .5f;
    const float icon_span = show_emblem ? icon_width + 7.0f : 0.0f;
    float size = 21.0f;
    if (d->text_width) {
        const float text_width = d->text_width(label,size,HF_FACE_TITLE);
        const float available = now.right - now.left - 16.0f - icon_span;
        if (text_width > available) size *= available / text_width;
        if (show_emblem) {
            const float left = x - (d->text_width(label,size,HF_FACE_TITLE) + icon_span) * .5f;
            const HfRect icon = {left,y-icon_height*.5f,left+icon_width,y+icon_height*.5f};
            d->image(b->emblems[glyph],&icon,NULL,HF_RGBA(255,255,255,255));
        }
    }
    d->text(x + icon_span*.5f,y,label,size,HF_FACE_TITLE,HF_ALIGN_CENTRE,ink);
}

static void AfHatch(const HfDraw *d, AfGeometry now, bool modded)
{
    if (d->lines) {
        const float x0 = now.left + 3.5f, x1 = now.right - 3.5f;
        const float y0 = now.top + 3.5f, span = now.bottom - now.top - 7.0f;
        const HfColour hatch = modded ? HF_RGBA(229,57,43,58) : HF_RGBA(244,210,28,58);
        for (float x = x0 - span; x < x1; x += 7.0f) {
            const float start = x < x0 ? x0 : x;
            const float end = x + span > x1 ? x1 : x + span;
            if (end > start) {
                const HfPoint stroke[] = {{start,y0 + start - x},{end,y0 + end - x}};
                d->lines(stroke,2,hatch,1.6f,0);
            }
        }
    }
}

static bool AfRender(AfButton *b, const HfDraw *d, const HfInput *i, AfClient w, float dt)
{
    if (i && i->size >= offsetof(HfInput,closing) + sizeof i->closing && i->closing)
        AfReleaseImages(b,d);
    b->unsupported = !AfDrawable(d,w);
    if (!i || i->size < offsetof(HfInput, closing) + sizeof i->closing || i->closing ||
        b->unsupported || !AfSameView(b->ready,b->ready)) {
        b->shown = (AfGeometry){0};
        b->cue_clock_live = false;
        AfCancelPair(b);
        return false;
    }
    const AfGeometry now = {b->ready,w,d->width*.454f,d->height*.111f,
                                    d->width*.554f,d->height*.161f,d->pixels};
    AfMouse(b,i,now);
    const bool modded = now.view.mode == HF_ARMORY_VIEW_MODDED;
    const bool hover = AfContains(now,i);
    const HfColour ink = modded ? HF_RGBA(229,57,43,255) : HF_RGBA(255,224,28,255);
    const HfColour fill = modded ? HF_RGBA(35,12,11,233) : HF_RGBA(19,17,10,233);
    const HfColour edge = hover ? (modded ? HF_RGBA(255,75,56,255) : HF_RGBA(255,238,47,255)) : ink;
    d->rect(now.left,now.top,now.right,now.bottom,fill,edge,AF_BUTTON_BORDER);
    AfHatch(d,now,modded);
    AfRimTrail(b,d,now,dt);
    AfCaption(b,d,now,ink,dt);
    d->take_clicks(now.left,now.top,now.right,now.bottom);
    b->shown = now;
    return true;
}

static bool AfTake(AfButton *b, AfClient w, AfView *o)
{
    if (!b->pending.view.key.generation || !o) return false;
    if (!AfSameGeometry(b->pending,b->shown) || !AfSameWindow(b->pending.window,w) ||
        !AfSameView(b->ready,b->pending.view)) {
        AfCancelPair(b);
        return false;
    }
    if (b->ready.ui_sample <= b->pending.view.ui_sample) return false;
    *o = b->pending.view;
    b->pending = (AfGeometry){0};
    return true;
}
