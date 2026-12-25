#include "assets/assets.h"

#include <cstring>

namespace assets {

// --------------------------------------------------------------------------------- Wrapped text

namespace {

const char ELLIPSIS[] = "\u2026";

int limit(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

bool is_space(uint32_t c) {
  return c <= 0x20 || c == 0x7f || c == 0x85 || (c >= 0x2000 && c <= 0x200a && c != 0x2007) ||
         c == 0x2028 || c == 0x2029 || c == 0x3000;
}

int advance(const Font& font, uint32_t c) {
  const Glyph* g = font.find(c);
  return g ? g->advance : 0;
}

int width_of(const Font& font, const char* p, const char* end) {
  int w = 0;
  while (p < end) w += advance(font, utf8_next(p));
  return w;
}

uint32_t lower(uint32_t c) {
  if ((c >= 'A' && c <= 'Z') || (c >= 0xc0 && c <= 0xde && c != 0xd7)) return c + 32;
  return c;
}

bool is_upper(uint32_t c) { return lower(c) != c; }

bool is_vowel(uint32_t c) {
  c = lower(c);
  switch (c) {
    case 'a': case 'e': case 'i': case 'o': case 'u': case 'y': return true;
    default: return (c >= 0xe0 && c <= 0xe6) || (c >= 0xe8 && c <= 0xef) || (c >= 0xf2 && c <= 0xf6) ||
                    (c >= 0xf8 && c <= 0xfd);
  }
}

bool is_letter(uint32_t c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= 0xc0 && c < 0x250 && c != 0xd7 && c != 0xf7);
}

// Pairs of consonants that begin a syllable together.
bool stays_together(uint32_t a, uint32_t b) {
  switch (b) {
    case 'h': return a == 'c' || a == 'p' || a == 't' || a == 's' || a == 'r' || a == 'w';
    case 'k': return a == 'c';
    case 'r': return a == 'b' || a == 'c' || a == 'd' || a == 'f' || a == 'g' || a == 'k' || a == 'p' || a == 't' || a == 'w';
    case 'l': return a == 'b' || a == 'c' || a == 'f' || a == 'g' || a == 'k' || a == 'p';
    default: return false;
  }
}

bool break_after(uint32_t c) {
  return c == '-' || c == '/' || c == '_' || c == 0x2010 || c == 0x2012 || c == 0x2013 || c == 0x2014 || c == 0x200b;
}

// The best place to break the word [start, end) so that its beginning is at most `room` pixels
// wide: where a syllable ends, or with `force` anywhere, taking at least one character. Null
// when there is none. `tail` says whether a hyphen goes there.
const char* break_word(const Font& font, const char* start, const char* end, int room, bool force,
                      TextLine::Tail& tail) {
  struct Char {
    const char* at;
    uint16_t c;
    uint16_t pen;
  };
  constexpr int MAX = 128;
  Char w[MAX];
  int n = 0, pen = 0, beyond = 0;
  for (const char* p = start; p < end && n < MAX && beyond < 6;) {
    const char* at = p;
    const uint32_t c = utf8_next(p);
    if (advance(font, c) == 0 && c != 0xad) continue;
    w[n++] = Char{at, uint16_t(c > 0xffff ? 0xfffd : lower(c)), uint16_t(pen)};
    if (pen > room) ++beyond;
    pen += advance(font, c);
  }
  auto upper_at = [&](int i) {
    const char* p = w[i].at;
    return is_upper(utf8_next(p));
  };
  auto consonant = [&](int i) { return i < n && is_letter(w[i].c) && !is_vowel(w[i].c); };
  const int hyphen = text_width(font, "-");

  const char* anywhere = nullptr;
  TextLine::Tail anywhere_tail = TextLine::None;
  const char* best = nullptr;
  int head = 0;  // letters before i, since the last character that isn't one
  bool vowel = false, soft = false;  // soft: the text says where to break
  for (int i = 0; i < n; ++i) {
    const uint32_t c = w[i].c;
    const bool letter = is_letter(c);
    if (i > 0) {
      const uint32_t b = w[i - 1].c;
      if (w[i].pen + hyphen <= room) {
        int onset = 0;  // the consonants from here to the next vowel, if they can start a syllable
        if (consonant(i)) {
          onset = !consonant(i + 1) ? 1
                  : stays_together(c, w[i + 1].c) && !consonant(i + 2) ? 2
                  : c == 's' && w[i + 1].c == 'c' && i + 2 < n && w[i + 2].c == 'h' && !consonant(i + 3) ? 3
                  : 0;
        }
        const int v = i + onset;
        const bool syllable = onset && v < n && is_vowel(w[v].c) && v + 1 < n && (onset > 1 || is_letter(w[v + 1].c)) &&
                              head >= 3 && vowel && !(is_letter(b) && !is_vowel(b) && stays_together(b, c));
        // Ver-ordnung, ver-einbart: not Ve-rordnung.
        auto ver = [&](int k) { return k >= 2 && w[k - 2].c == 'v' && w[k - 1].c == 'e' && w[k].c == 'r'; };
        const bool prefix = ver(i - 1) && is_vowel(c) && i + 2 < n && is_letter(w[i + 1].c) && is_letter(w[i + 2].c);
        const bool camel = letter && head >= 2 && upper_at(i) && !upper_at(i - 1);
        if (c == 0xad) soft = true;
        if (c == 0xad || (!soft && ((syllable && !ver(i)) || prefix || camel))) {
          best = w[i].at;
          tail = TextLine::Hyphen;
        } else if (!soft && (b == '.' || b == '=' || b == '&' || b == '?' || b == ':')) {
          best = w[i].at;
          tail = TextLine::None;
        }
        anywhere = w[i].at;
        anywhere_tail = letter && is_letter(b) ? TextLine::Hyphen : TextLine::None;
      } else if (!anywhere && (i == 1 || w[i].pen <= room)) {
        anywhere = w[i].at;  // no room for a hyphen
      }
    }
    if (c == 0xad) continue;
    head = letter ? head + 1 : 0;
    vowel = letter && (vowel || is_vowel(c));
  }
  if (best || !force) return best;
  tail = anywhere_tail;
  return anywhere ? anywhere : end;
}

const char* trim_right(const char* start, const char* end) {
  while (end > start && uint8_t(end[-1]) <= 0x20) --end;
  return end;
}

}  // namespace

int wrap_text(const Font& font, const char* text, int max_width, TextLine* lines, int max_lines) {
  const char* end = text + strlen(text);
  const char* p = text;
  int n = 0;
  auto skip_spaces = [&](const char* q) {
    while (q < end) {
      const char* r = q;
      const uint32_t c = utf8_next(r);
      if (c == '\n' || !is_space(c)) break;
      q = r;
    }
    return q;
  };
  auto emit = [&](const char* from, const char* to, TextLine::Tail tail) {
    to = trim_right(from, to);
    if (to - from > 0xffff) to = from + 0xffff;
    int w = width_of(font, from, to);
    if (tail == TextLine::Hyphen) w = width_of(font, from, to) + text_width(font, "-");
    if (tail == TextLine::Ellipsis) w = width_of(font, from, to) + text_width(font, ELLIPSIS);
    lines[n++] = TextLine{from, uint16_t(to - from), uint16_t(limit(w, 0, 0xffff)), tail};
  };

  end = trim_right(text, end);
  p = skip_spaces(p);
  while (p < end && n < max_lines) {
    const char* start = p;
    const char* fit = start;   // the end of what fits
    const char* next = start;  // where the next line starts
    TextLine::Tail tail = TextLine::None;
    bool newline = false;
    const char* q = start;
    while (q < end) {
      // A word: up to a space, or just after a hyphen.
      const char* w = skip_spaces(q);
      if (w < end && *w == '\n') {
        newline = true;
        next = w + 1;
        break;
      }
      const char* e = w;
      while (e < end) {
        const char* r = e;
        const uint32_t c = utf8_next(r);
        if (is_space(c)) break;
        e = r;
        if (break_after(c) && e - w > 2 && e < end && *e != '/') break;
      }
      if (width_of(font, start, e) <= max_width) {
        fit = next = q = e;
        continue;
      }
      // It doesn't fit. Hyphenate it if it never would, or if the line is still mostly empty.
      const bool too_long = width_of(font, w, e) > max_width;
      const int used = width_of(font, start, w);
      const bool emptyish = used < max_width * 11 / 20;
      if (too_long || emptyish) {
        TextLine::Tail t = TextLine::None;
        const char* at = break_word(font, w, e, max_width - used, fit == start, t);
        if (at) {
          fit = next = at;
          tail = t;
        }
      }
      break;
    }
    const char* rest = skip_spaces(next);
    if (n == max_lines - 1 && rest < end) {
      // The last line, and there is more: as many whole words as fit with an ellipsis, or
      // characters, where that would leave the line half empty.
      const int room = max_width - text_width(font, ELLIPSIS);
      const char* cut = start;
      const char* word = start;
      int pen = 0;
      bool in_word = false;
      for (const char* c = start; c < end;) {
        const char* before = c;
        const uint32_t cp = utf8_next(c);
        if (cp == '\n') {
          word = cut = before;
          break;
        }
        if (is_space(cp)) {
          if (in_word) word = before;
          in_word = false;
        } else {
          in_word = true;
        }
        pen += advance(font, cp);
        if (pen > room) break;
        cut = c;
      }
      if (width_of(font, start, word) >= room / 2) cut = word;
      while (cut > start && strchr(" ,;:.-/(&", cut[-1])) --cut;
      emit(start, cut, TextLine::Ellipsis);
      return n;
    }
    if (fit == start && !newline) break;  // can't happen: every line takes a character
    emit(start, fit, tail);
    p = newline ? skip_spaces(next) : rest;
    if (!newline && p < end && *p == '\n') p = skip_spaces(p + 1);
  }
  return n;
}

int draw_text(Canvas& canvas, const Font& font, int x, int y, const TextLine& line, uint8_t c) {
  for (const char *p = line.text, *end = p + line.bytes; p < end;) {
    const Glyph* g = font.find(utf8_next(p));
    if (!g) continue;
    canvas.blit1(x + g->dx, y + g->dy, font.bits + g->offset, g->w, g->h, c);
    x += g->advance;
  }
  if (line.tail == TextLine::Hyphen) return canvas.text(x, y, font, "-", c);
  if (line.tail == TextLine::Ellipsis) return canvas.text(x, y, font, ELLIPSIS, c);
  return x;
}

// ------------------------------------------------------------------------------------- Pictures

namespace {

bool bit(const Bitmap& b, int x, int y) { return b.bits[y * ((b.w + 7) / 8) + (x >> 3)] & (0x80 >> (x & 7)); }

int nibble(const Image& i, int x, int y) {
  const uint8_t v = i.px[y * ((i.w + 1) / 2) + (x >> 1)];
  return x & 1 ? v & 15 : v >> 4;
}

// Calls put(row, x, source x, source y) for the pixels of a w x h picture scaled around (cx, cy).
template <typename Put>
void scaled(Canvas& canvas, int w, int h, int cx, int cy, int scale, Put put) {
  if (scale <= 0) return;
  const int out_w = w * scale >> 8, out_h = h * scale >> 8;
  if (out_w <= 0 || out_h <= 0) return;
  const int left = cx - out_w / 2, top = cy - out_h / 2;
  const int x0 = left < 0 ? 0 : left, x1 = left + out_w > W ? W : left + out_w;
  const int y0 = top < 0 ? 0 : top, y1 = top + out_h > H ? H : top + out_h;
  const uint32_t step_x = (uint32_t(w) << 16) / uint32_t(out_w), step_y = (uint32_t(h) << 16) / uint32_t(out_h);
  for (int y = y0; y < y1; ++y) {
    const int v = int((uint32_t(y - top) * step_y + step_y / 2) >> 16);
    uint8_t* row = canvas.px + y * W;
    uint32_t u = uint32_t(x0 - left) * step_x + step_x / 2;
    for (int x = x0; x < x1; ++x, u += step_x) put(row, x, int(u >> 16), v);
  }
}

}  // namespace

void draw(Canvas& canvas, const Image& i, int x, int y, const uint8_t colors[16]) {
  const int x0 = x < 0 ? -x : 0, x1 = x + i.w > W ? W - x : i.w;
  const int y0 = y < 0 ? -y : 0, y1 = y + i.h > H ? H - y : i.h;
  for (int v = y0; v < y1; ++v) {
    uint8_t* row = canvas.px + (y + v) * W + x;
    for (int u = x0; u < x1; ++u) {
      const int p = nibble(i, u, v);
      if (p != CLEAR && colors[p] != SKIP) row[u] = colors[p];
    }
  }
}

void draw_scaled(Canvas& canvas, const Bitmap& b, int cx, int cy, int scale, uint8_t c) {
  scaled(canvas, b.w, b.h, cx, cy, scale, [&](uint8_t* row, int x, int u, int v) {
    if (bit(b, u, v)) row[x] = c;
  });
}

void draw_scaled(Canvas& canvas, const Image& i, int cx, int cy, int scale, const uint8_t* colors) {
  scaled(canvas, i.w, i.h, cx, cy, scale, [&](uint8_t* row, int x, int u, int v) {
    const int p = nibble(i, u, v);
    if (p == CLEAR) return;
    const int c = colors ? colors[p] : p;
    if (c != SKIP) row[x] = uint8_t(c);
  });
}

void draw_eyes(Canvas& canvas, const Citizen& citizen, int x, int y, int look_x, int look_y, int lid) {
  look_x = limit(look_x, -100, 100);
  look_y = limit(look_y, -100, 100);
  lid = limit(lid, 0, 100);
  // Keep the pupil in a round eye when it looks into a corner.
  const int reach = (look_x < 0 ? -look_x : look_x) + (look_y < 0 ? -look_y : look_y);
  if (reach > 140) {
    look_x = look_x * 140 / reach;
    look_y = look_y * 140 / reach;
  }
  auto along = [](int rest, int lo, int hi, int look) {
    return rest + (look < 0 ? (rest - lo) * look - 50 : (hi - rest) * look + 50) / 100;
  };
  for (int i = 0; i < citizen.eye_count; ++i) {
    const Eye& e = citizen.eyes[i];
    const int px = along(e.px, e.left, e.right, look_x), py = along(e.py, e.up, e.down, look_y);
    const bool free = e.white.w == 0;
    const Bitmap& frame = free ? e.pupil : e.white;
    const int left = x + e.x + (free ? px : 0), top = y + e.y + (free ? py : 0);
    // The lids meet a little below the middle.
    const int seam = frame.h * 58 / 100;
    const int open = seam * lid / 100, shut = frame.h - (frame.h - seam) * lid / 100;
    const int lash = lid ? limit(open - e.lash / 2, 0, frame.h) : 0;
    const int lash_end = lid ? lash + e.lash : 0;
    for (int v = 0; v < frame.h; ++v) {
      const bool on_lash = v >= lash && v < lash_end;
      if (!on_lash && (v < open || v >= shut)) continue;
      const int pv = v - py;
      for (int u = 0; u < frame.w; ++u) {
        const bool inside = bit(frame, u, v);
        if (!inside && !(on_lash && free)) continue;
        uint8_t c = free ? e.pupil_color : e.white_color;
        const int pu = u - px;
        if (on_lash) c = e.lash_color;
        else if (!free && pv >= 0 && pv < e.pupil.h && pu >= 0 && pu < e.pupil.w && bit(e.pupil, pu, pv)) c = e.pupil_color;
        canvas.pixel(left + u, top + v, c);
      }
    }
  }
}

void draw(Canvas& canvas, const Citizen& citizen, int x, int y, int look_x, int look_y, int lid,
          const uint8_t* body_colors) {
  if (body_colors) draw(canvas, citizen.body, x, y, body_colors);
  else draw(canvas, citizen.body, x, y);
  draw_eyes(canvas, citizen, x, y, look_x, look_y, lid);
}

// ------------------------------------------------------------------------------------- Outlines

void draw_line(Canvas& canvas, int x0, int y0, int x1, int y1, uint8_t c, int pen) {
  if (pen < 1) return;
  // Clip to the surface plus the pen first, so that far ends cost nothing.
  const int lo = -pen, hi_x = W + pen, hi_y = H + pen;
  auto side = [&](int x, int y) {
    return (x < lo ? 1 : x > hi_x ? 2 : 0) | (y < lo ? 4 : y > hi_y ? 8 : 0);
  };
  int c0 = side(x0, y0), c1 = side(x1, y1);
  for (int i = 0; (c0 | c1) && i < 8; ++i) {
    if (c0 & c1) return;
    const int out = c0 ? c0 : c1;
    const int64_t dx = int64_t(x1) - x0, dy = int64_t(y1) - y0;
    int x, y;
    if (out & 12) {
      y = out & 4 ? lo : hi_y;
      x = int(x0 + dx * (int64_t(y) - y0) / dy);
    } else {
      x = out & 1 ? lo : hi_x;
      y = int(y0 + dy * (int64_t(x) - x0) / dx);
    }
    if (out == c0) {
      x0 = x;
      y0 = y;
      c0 = side(x, y);
    } else {
      x1 = x;
      y1 = y;
      c1 = side(x, y);
    }
  }
  const int dx = x1 > x0 ? x1 - x0 : x0 - x1, sx = x0 < x1 ? 1 : -1;
  const int dy = y1 > y0 ? y0 - y1 : y1 - y0, sy = y0 < y1 ? 1 : -1;
  const int off = (pen - 1) / 2;
  int err = dx + dy;
  for (;;) {
    if (pen == 1) {
      if (x0 >= 0 && x0 < W && y0 >= 0 && y0 < H) canvas.px[y0 * W + x0] = c;
    } else {
      canvas.rect(x0 - off, y0 - off, pen, pen, c);
    }
    if (x0 == x1 && y0 == y1) return;
    const int e2 = 2 * err;
    if (e2 >= dy) {
      err += dy;
      x0 += sx;
    }
    if (e2 <= dx) {
      err += dx;
      y0 += sy;
    }
  }
}

namespace {

uint32_t isqrt(uint32_t v) {
  uint32_t r = 0;
  for (uint32_t bit = 1u << 30; bit; bit >>= 2) {
    if (v >= r + bit) {
      v -= r + bit;
      r = (r >> 1) + bit;
    } else {
      r >>= 1;
    }
  }
  return r;
}

}  // namespace

void draw(Canvas& canvas, const Outline& outline, int cx, int cy, int scale, uint8_t c, uint32_t from,
                 uint32_t to, int pen) {
  // Lengths along the outline in sixteenths of a pixel, to match the points.
  const int64_t a = int64_t(from) * 16, b = int64_t(to) * 16;
  int64_t stroke_start = 0;
  auto put = [&](int v, int center) { return center + int((int64_t(v) * scale + 2048) >> 12); };
  for (int i = 0; i < outline.stroke_count; ++i) {
    const Stroke& st = outline.strokes[i];
    const int64_t stroke_end = stroke_start + int64_t(st.length) * 16;
    if (stroke_end <= a) {
      stroke_start = stroke_end;
      continue;
    }
    if (stroke_start >= b) return;
    const Point* p = outline.points + st.first;
    const int segments = st.closed ? st.count : st.count - 1;
    int64_t at = stroke_start;
    const bool whole = stroke_start >= a && stroke_end <= b;
    for (int k = 0; k < segments; ++k) {
      Point p0 = p[k], p1 = p[k + 1 == st.count ? 0 : k + 1];
      if (!whole) {
        const int dx = p1.x - p0.x, dy = p1.y - p0.y;
        const int len = int(isqrt(uint32_t(dx * dx) + uint32_t(dy * dy)));
        const int64_t seg_start = at;
        at += len;
        if (at <= a) continue;
        if (seg_start >= b) break;
        if (len > 0) {
          const int f = seg_start < a ? int(a - seg_start) : 0;
          const int t = at > b ? int(b - seg_start) : len;
          const Point q = p0;
          p0 = Point{int16_t(q.x + dx * f / len), int16_t(q.y + dy * f / len)};
          p1 = Point{int16_t(q.x + dx * t / len), int16_t(q.y + dy * t / len)};
        }
      }
      draw_line(canvas, put(p0.x, cx), put(p0.y, cy), put(p1.x, cx), put(p1.y, cy), c, pen);
    }
    stroke_start = stroke_end;
  }
}

}  // namespace assets
