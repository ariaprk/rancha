#include "RanchaIconProvider.h"

#include <QColor>
#include <QDebug>
#include <QStringList>

#include <algorithm>
#include <cmath>

namespace {

void rgbToHsv(double r, double g, double b, double& h, double& s, double& v) {
  const double max = std::max({r, g, b});
  const double min = std::min({r, g, b});
  const double delta = max - min;
  v = max;
  s = max <= 0.0 ? 0.0 : delta / max;
  if (delta <= 0.0) {
    h = 0.0;
    return;
  }
  if (max == r) h = (g - b) / delta + (g < b ? 6.0 : 0.0);
  else if (max == g) h = (b - r) / delta + 2.0;
  else h = (r - g) / delta + 4.0;
  h /= 6.0;
}

void hsvToRgb(double h, double s, double v, int& r, int& g, int& b) {
  h -= std::floor(h);
  const double hh = h * 6.0;
  const int sector = static_cast<int>(hh) % 6;
  const double f = hh - std::floor(hh);
  const double p = v * (1.0 - s);
  const double q = v * (1.0 - s * f);
  const double t = v * (1.0 - s * (1.0 - f));
  double rr = 0.0, gg = 0.0, bb = 0.0;
  switch (sector) {
    case 0: rr = v; gg = t; bb = p; break;
    case 1: rr = q; gg = v; bb = p; break;
    case 2: rr = p; gg = v; bb = t; break;
    case 3: rr = p; gg = q; bb = v; break;
    case 4: rr = t; gg = p; bb = v; break;
    default: rr = v; gg = p; bb = q; break;
  }
  r = std::clamp(static_cast<int>(std::lround(rr * 255.0)), 0, 255);
  g = std::clamp(static_cast<int>(std::lround(gg * 255.0)), 0, 255);
  b = std::clamp(static_cast<int>(std::lround(bb * 255.0)), 0, 255);
}

}  // namespace

RanchaIconProvider::RanchaIconProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

QImage RanchaIconProvider::source() {
  QMutexLocker lock(&mutex_);
  if (source_.isNull()) {
    QImage loaded(QStringLiteral(":/qt/qml/Rancha/assets/icons/rancha.png"));
    if (!loaded.isNull()) source_ = loaded.convertToFormat(QImage::Format_RGBA8888);
    if (source_.isNull()) qWarning("RanchaIconProvider: could not load the bundled Rancha icon");
  }
  return source_;
}

QImage RanchaIconProvider::requestImage(const QString& id, QSize* size, const QSize& requestedSize) {
  const QImage base = source();
  if (base.isNull()) return QImage();

  // id is "<fromHex>/<toHex>" (any generated QML cache suffix after '?' is already stripped by Qt).
  const QStringList parts = id.split(QLatin1Char('/'), Qt::SkipEmptyParts);
  QColor from = parts.size() > 0 ? QColor(QStringLiteral("#") + parts.at(0)) : QColor();
  QColor to = parts.size() > 1 ? QColor(QStringLiteral("#") + parts.at(1)) : from;
  if (!from.isValid()) from = QColor(0x6c, 0x8c, 0xff);
  if (!to.isValid()) to = from;

  QSize target = base.size();
  if (requestedSize.isValid() && requestedSize.width() > 0 && requestedSize.height() > 0)
    target = requestedSize.scaled(base.size(), Qt::KeepAspectRatio).expandedTo(QSize(1, 1));

  const QString key = from.name(QColor::HexRgb) + QLatin1Char('-') + to.name(QColor::HexRgb) + QLatin1Char('@') +
                      QString::number(target.width());
  QImage result;
  {
    QMutexLocker lock(&mutex_);
    auto found = cache_.constFind(key);
    if (found != cache_.constEnd()) result = found.value();
    if (!result.isNull()) {
      if (size) *size = result.size();
      return result;
    }
  }

  result = tinted(base, from, to);
  if (result.size() != target) result = result.scaled(target, Qt::KeepAspectRatio, Qt::SmoothTransformation);
  if (result.isNull()) return result;

  {
    QMutexLocker lock(&mutex_);
    if (cache_.size() > 24) cache_.clear();
    cache_.insert(key, result);
  }
  if (size) *size = result.size();
  return result;
}

QImage RanchaIconProvider::tinted(const QImage& source, const QColor& from, const QColor& to) {
  QImage out = source.copy();
  const int w = out.width();
  const int h = out.height();
  const QColor c0 = from.toRgb();
  const QColor c1 = to.toRgb();

  double hf = 0.0, sf = 0.0, vf = 0.0;
  double ht = 0.0, st = 0.0, vt = 0.0;
  rgbToHsv(c0.redF(), c0.greenF(), c0.blueF(), hf, sf, vf);
  rgbToHsv(c1.redF(), c1.greenF(), c1.blueF(), ht, st, vt);
  double dh = ht - hf;
  if (dh > 0.5) dh -= 1.0;
  else if (dh < -0.5) dh += 1.0;

  const double fr = c0.redF(), fg = c0.greenF(), fb = c0.blueF();
  const double tr = c1.redF(), tg = c1.greenF(), tb = c1.blueF();

  for (int y = 0; y < h; ++y) {
    uchar* line = out.scanLine(y);
    const double ty = h > 1 ? static_cast<double>(y) / (h - 1) : 0.0;
    for (int x = 0; x < w; ++x) {
      uchar* p = line + x * 4;
      const int a = p[3];
      if (a == 0) continue;
      const int r = p[0], g = p[1], b = p[2];
      // Paper, white skin and empty background stay untouched.
      if (r > 236 && g > 236 && b > 236) continue;

      const double xr = r / 255.0, xg = g / 255.0, xb = b / 255.0;
      double hh = 0.0, ss = 0.0, vv = 0.0;
      rgbToHsv(xr, xg, xb, hh, ss, vv);
      // The illustration's ink and fills are blue (roughly 180-252 degrees). Leave anything else alone.
      if (!(ss > 0.08 && hh >= 0.50 && hh <= 0.70)) continue;

      const double mx = w > 1 ? static_cast<double>(x) / (w - 1) : 0.0;
      const double mxSoft = std::clamp((mx - 0.08) / 0.84, 0.0, 1.0);  // gradient reaches both stops over the drawing
      const double ms = sf + (st - sf) * mxSoft;
      const double mv = vf + (vt - vf) * mxSoft;

      if (ms < 0.05 || mv < 0.05) {
        // Near-white / near-black accent (the "White" or "Black" icon tone): shade the drawing in that ink.
        const double lum = (0.299 * xr + 0.587 * xg + 0.114 * xb - 0.08) / 0.78;
        const double t = std::clamp(lum, 0.0, 1.0);
        const double br = fr + (tr - fr) * mxSoft;
        const double bgc = fg + (tg - fg) * mxSoft;
        const double bb = fb + (tb - fb) * mxSoft;
        const double dark = 0.42;
        const double lightMix = 0.42;
        const double dr = br * dark, dg = bgc * dark, db = bb * dark;
        const double lr = br + (1.0 - br) * lightMix, lg = bgc + (1.0 - bgc) * lightMix,
                     lb = bb + (1.0 - bb) * lightMix;
        p[0] = static_cast<uchar>(std::clamp(std::lround((dr + (lr - dr) * t) * 255.0), 0L, 255L));
        p[1] = static_cast<uchar>(std::clamp(std::lround((dg + (lg - dg) * t) * 255.0), 0L, 255L));
        p[2] = static_cast<uchar>(std::clamp(std::lround((db + (lb - db) * t) * 255.0), 0L, 255L));
        continue;
      }

      const double th = hf + dh * mxSoft;
      const double ns = std::clamp(ss * (0.75 + 0.45 * ms), 0.0, 1.0);
      const double nv = std::clamp(vv * (0.82 + 0.28 * mv), 0.0, 1.0);
      int nr = 0, ng = 0, nb = 0;
      hsvToRgb(th, ns, nv, nr, ng, nb);
      p[0] = static_cast<uchar>(nr);
      p[1] = static_cast<uchar>(ng);
      p[2] = static_cast<uchar>(nb);
    }
  }
  return out;
}
