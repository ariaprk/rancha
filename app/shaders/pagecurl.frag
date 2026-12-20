#version 440
// Page curl for the reader: one leaf of the book, rolled around a cylinder (the "curl") that moves with the held corner.
// Everything is computed in "page coordinates": x runs from the spine (0) to the outer edge (W), y runs down the page
// (0 .. H). The held corner starts at the page corner K = (W, yK) and the finger is at C ("held"). The leaf keeps its
// length, so the part of the page behind the fold lies flat again on the other side, face down (the back of the leaf).
// Compiled to .qsb by qt_add_shaders (CMakeLists.txt).

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
  mat4 qt_Matrix;
  float qt_Opacity;
  vec2 itemSize;     // size of the item in pixels (2 pages wide, the page and a margin above and below)
  float spine;       // x of the spine inside the item (pixels)
  float dirSign;     // +1: the outer edge is on the right (left-to-right books), -1: on the left
  vec2 pageSize;     // W, H
  vec2 cornerPos;    // K: the corner that is held, in page coordinates
  vec2 heldPos;      // C: where it is now
  float marginY;     // page y = item y - marginY
  float radius0;     // the curl radius when the page is well lifted (pixels)
  float hasBack;     // 1 when the back of the leaf is a real page, 0 for blank paper
  float effects;     // 1 when the extra details are on (soft shadow, paper edge highlight)
  vec4 paper;        // color of the blank back
};

layout(binding = 1) uniform sampler2D frontTex;   // the page that is lifted
layout(binding = 2) uniform sampler2D backTex;    // the page that shows on the back of the leaf

const float PI = 3.14159265;

// 1 inside the page rectangle, 0 outside, with a one pixel soft edge
float coverage(vec2 q) {
  vec2 d = min(q, pageSize - q);
  return clamp(min(d.x, d.y) + 0.5, 0.0, 1.0);
}

// premultiplied "a over b"
vec4 over(vec4 a, vec4 b) { return a + b * (1.0 - a.a); }

// Texture coordinates of a point in page coordinates. The page pictures are drawn left to right, so in
// a right-to-left book (the outer edge on the left) the page coordinate x runs against the picture.
vec2 pageUv(vec2 q) {
  float u = q.x / pageSize.x;
  if (dirSign < 0.0) u = 1.0 - u;
  return vec2(u, q.y / pageSize.y);
}

// 1 on the cut edge of the sheet, 0 inside it: the light catching the paper edge.
float edgeGlow(vec2 q) {
  vec2 e = min(q, pageSize - q);
  return 1.0 - clamp(min(e.x, e.y) / 1.6, 0.0, 1.0);
}

void main() {
  // this pixel in page coordinates
  vec2 px = vec2(qt_TexCoord0.x * itemSize.x, qt_TexCoord0.y * itemSize.y);
  vec2 p = vec2(dirSign * (px.x - spine), px.y - marginY);

  vec2 K = cornerPos;
  vec2 C = heldPos;
  float D = length(K - C);
  if (D < 0.5) {            // not lifted yet: the flat front of the page, as it was before the turn
    vec4 t0 = texture(frontTex, pageUv(p));
    fragColor = vec4(t0.rgb, 1.0) * (coverage(p) * t0.a * qt_Opacity);
    return;
  }
  vec2 d = (K - C) / D;     // the direction the page is peeled along

  // Curl radius: tight when only the corner is lifted, full in the middle, gone when the leaf lies flat again.
  float W = pageSize.x;
  float r = min(radius0, min(D / PI, 0.6 * (2.0 * W - D) / PI));
  r = max(r, 0.5);
  // The fold starts at "a" along d; the page length from there to the corner is (D + pi r) / 2.
  float a = dot(K, d) - 0.5 * (D + PI * r);
  float x = dot(p, d) - a;  // distance from the start of the curl, along d

  vec4 shadowLayer = vec4(0.0);
  vec4 frontLayer = vec4(0.0);
  vec4 backLayer = vec4(0.0);

  // --- the front of the page, still lying flat (x < 0) or going up the roll (0 <= x <= r)
  if (x <= r) {
    float uf = x < 0.0 ? x : r * asin(clamp(x / r, -1.0, 1.0));
    vec2 q = p + d * (uf - x);
    float cov = coverage(q);
    if (cov > 0.0) {
      vec4 t = texture(frontTex, pageUv(q));
      float shade = 1.0;
      if (x >= 0.0) {
        float s = x / r;                          // 0 at the foot of the roll, 1 at the top
        shade = 1.0 - 0.30 * s * s;               // the rising side turns away from the light
      } else {
        // the flat page beside the leaf's back sits in its soft shadow (a halo around the back's outline)
        vec2 qb = p + d * (PI * r - 2.0 * x);
        vec2 e = min(qb, pageSize - qb);
        float halo = clamp(1.0 + min(e.x, e.y) / (0.06 * W + 10.0), 0.0, 1.0);
        shade = 1.0 - 0.30 * halo * halo;
      }
      shade *= 1.0 + 0.16 * edgeGlow(q) * effects;
      frontLayer = vec4(t.rgb * shade, 1.0) * (cov * t.a);
    }
  }

  // --- the back of the leaf: over the cylinder's second half and then flat, face down, behind the fold
  {
    float ub = x < 0.0 ? PI * r - x : (x <= r ? PI * r - r * asin(clamp(x / r, -1.0, 1.0)) : -1.0);
    if (ub >= 0.0) {
      vec2 q = p + d * (ub - x);
      float cov = coverage(q);
      if (cov > 0.0) {
        vec2 uvb = pageUv(q);
        vec4 t = texture(backTex, vec2(1.0 - uvb.x, uvb.y));
        vec3 col = mix(paper.rgb, t.rgb, t.a * hasBack);
        float shade = 1.0;
        if (x >= 0.0) {
          float s = x / r;
          shade = 0.80 + 0.20 * (1.0 - s);        // darker toward the top of the roll, light again at the fold
          shade += 0.10 * pow(max(1.0 - abs(s - 0.35) * 3.0, 0.0), 2.0);   // a soft highlight on the roll
          shade += 0.08 * effects * pow(clamp(s, 0.0, 1.0), 6.0);          // the lit ridge of the paper at the top
        } else {
          shade = 0.97;                           // the back is a little less bright than the front
        }
        shade *= 1.0 + 0.14 * edgeGlow(q) * effects;
        backLayer = vec4(col * shade, 1.0) * cov;
      }
    }
  }

  // --- the shadow of the roll on what is under the leaf (the next page, revealed as the leaf goes)
  if (x > 0.0) {
    float cov = coverage(p);
    float d2 = max(x - 0.4 * r, 0.0);
    float s;
    if (effects > 0.5) {
      // a tight core under the roll and a wide, soft fringe around it
      s = 0.27 * exp(-d2 / (r * 1.4 + 12.0)) + 0.13 * exp(-d2 / (r * 4.5 + 54.0));
    } else {
      s = 0.34 * exp(-d2 / (r * 1.8 + 12.0));
    }
    shadowLayer = vec4(0.0, 0.0, 0.0, s * cov);
  }

  vec4 res = over(backLayer, over(frontLayer, shadowLayer));
  fragColor = res * qt_Opacity;
}
