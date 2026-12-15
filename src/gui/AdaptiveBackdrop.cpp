#include "gui/AdaptiveBackdrop.hpp"

#include <QLinearGradient>
#include <QPainter>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace {

constexpr int kTexSize = 72;
constexpr int kBlurRadius = 5;
constexpr int kBlurPasses = 3;
constexpr int kFrameWidth = 160;
constexpr int kFrameHeight = 90;

std::array<QColor, 5> fallbackPalette(bool vibrant) {
    if (vibrant) {
        return {
            QColor(QStringLiteral("#4f46e5")),
            QColor(QStringLiteral("#06b6d4")),
            QColor(QStringLiteral("#9333ea")),
            QColor(QStringLiteral("#ec4899")),
            QColor(QStringLiteral("#2563eb")),
        };
    }
    return {
        QColor(48, 62, 128),
        QColor(92, 54, 134),
        QColor(34, 84, 118),
        QColor(112, 60, 112),
        QColor(38, 52, 92),
    };
}

QColor normalizeOrbColor(const QColor& raw, bool preserveLowSaturation, bool vibrant) {
    float h = 0.0f;
    float s = 0.0f;
    float v = 0.0f;
    raw.getHsvF(&h, &s, &v);
    if (h < 0.0f) h = 0.62f;

    const float targetS = preserveLowSaturation
        ? std::clamp(s, vibrant ? 0.10f : 0.05f, vibrant ? 0.45f : 0.35f)
        : std::clamp(s, vibrant ? 0.68f : 0.45f, vibrant ? 0.98f : 0.88f);
    const float targetV = std::clamp(v, vibrant ? 0.50f : 0.36f, vibrant ? 0.92f : 0.76f);
    return QColor::fromHsvF(h, targetS, targetV);
}

QColor lerpColor(const QColor& a, const QColor& b, qreal t) {
    const qreal k = std::clamp(t, 0.0, 1.0);
    return QColor::fromRgbF(
        a.redF() + (b.redF() - a.redF()) * k,
        a.greenF() + (b.greenF() - a.greenF()) * k,
        a.blueF() + (b.blueF() - a.blueF()) * k,
        a.alphaF() + (b.alphaF() - a.alphaF()) * k);
}

QImage buildFallbackMesh(bool vibrant) {
    QImage tex(kTexSize, kTexSize, QImage::Format_ARGB32);
    const QColor c00 = vibrant ? QColor(QStringLiteral("#2d248a"))
                               : QColor(QStringLiteral("#151d36"));
    const QColor c10 = vibrant ? QColor(QStringLiteral("#0b6e8e"))
                               : QColor(QStringLiteral("#241a38"));
    const QColor c01 = vibrant ? QColor(QStringLiteral("#8e1f68"))
                               : QColor(QStringLiteral("#122633"));
    const QColor c11 = vibrant ? QColor(QStringLiteral("#153b82"))
                               : QColor(QStringLiteral("#0c101b"));
    const QColor center = QColor(QStringLiteral("#5521a8"));

    for (int y = 0; y < kTexSize; ++y) {
        const qreal v = static_cast<qreal>(y) / (kTexSize - 1);
        auto* row = reinterpret_cast<QRgb*>(tex.scanLine(y));
        for (int x = 0; x < kTexSize; ++x) {
            const qreal u = static_cast<qreal>(x) / (kTexSize - 1);
            const QColor top = lerpColor(c00, c10, u);
            const QColor bottom = lerpColor(c01, c11, u);
            QColor color = lerpColor(top, bottom, v);
            if (vibrant) {
                const qreal centerWeight =
                    (1.0 - std::abs(2.0 * u - 1.0)) * (1.0 - std::abs(2.0 * v - 1.0)) * 0.55;
                color = lerpColor(color, center, centerWeight);
            }
            row[x] = color.rgba();
        }
    }
    return tex;
}

void boxBlurSeparable(QImage& img, int radius, int passes) {
    const int w = img.width();
    const int h = img.height();
    if (w <= 0 || h <= 0 || radius <= 0) return;

    const int kernel = radius * 2 + 1;
    std::vector<QRgb> temp(static_cast<std::size_t>(w * h));

    for (int pass = 0; pass < passes; ++pass) {
        for (int y = 0; y < h; ++y) {
            const auto* src = reinterpret_cast<const QRgb*>(img.constScanLine(y));
            int sumR = 0;
            int sumG = 0;
            int sumB = 0;
            for (int k = -radius; k <= radius; ++k) {
                const QRgb px = src[std::clamp(k, 0, w - 1)];
                sumR += qRed(px);
                sumG += qGreen(px);
                sumB += qBlue(px);
            }
            for (int x = 0; x < w; ++x) {
                temp[static_cast<std::size_t>(y * w + x)] =
                    qRgba(sumR / kernel, sumG / kernel, sumB / kernel, 255);
                const QRgb outPx = src[std::clamp(x - radius, 0, w - 1)];
                const QRgb inPx = src[std::clamp(x + radius + 1, 0, w - 1)];
                sumR += qRed(inPx) - qRed(outPx);
                sumG += qGreen(inPx) - qGreen(outPx);
                sumB += qBlue(inPx) - qBlue(outPx);
            }
        }

        for (int x = 0; x < w; ++x) {
            int sumR = 0;
            int sumG = 0;
            int sumB = 0;
            for (int k = -radius; k <= radius; ++k) {
                const QRgb px = temp[static_cast<std::size_t>(std::clamp(k, 0, h - 1) * w + x)];
                sumR += qRed(px);
                sumG += qGreen(px);
                sumB += qBlue(px);
            }
            for (int y = 0; y < h; ++y) {
                auto* dst = reinterpret_cast<QRgb*>(img.scanLine(y));
                dst[x] = qRgba(sumR / kernel, sumG / kernel, sumB / kernel, 255);
                const QRgb outPx =
                    temp[static_cast<std::size_t>(std::clamp(y - radius, 0, h - 1) * w + x)];
                const QRgb inPx =
                    temp[static_cast<std::size_t>(std::clamp(y + radius + 1, 0, h - 1) * w + x)];
                sumR += qRed(inPx) - qRed(outPx);
                sumG += qGreen(inPx) - qGreen(outPx);
                sumB += qBlue(inPx) - qBlue(outPx);
            }
        }
    }
}

QImage buildBlurredTexture(const QImage& image, bool vibrant) {
    QImage tex;
    if (image.isNull()) {
        tex = buildFallbackMesh(vibrant);
    } else {
        const int side = std::min(image.width(), image.height());
        const QRect crop((image.width() - side) / 2, (image.height() - side) / 2, side, side);
        tex = image.copy(crop)
                  .scaled(kTexSize, kTexSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                  .convertToFormat(QImage::Format_ARGB32);

        for (int y = 0; y < kTexSize; ++y) {
            auto* row = reinterpret_cast<QRgb*>(tex.scanLine(y));
            for (int x = 0; x < kTexSize; ++x) {
                QColor c = QColor::fromRgba(row[x]);
                float h = 0.0f;
                float s = 0.0f;
                float v = 0.0f;
                c.getHsvF(&h, &s, &v);
                if (h < 0.0f) h = 0.0f;
                if (vibrant) {
                    s = std::clamp(s * 1.45f + (s > 0.08f ? 0.14f : 0.0f), 0.0f, 0.96f);
                    v = std::clamp(v * 0.88f + 0.10f, 0.14f, 0.86f);
                } else {
                    s = std::clamp(s * 1.28f + (s > 0.08f ? 0.06f : 0.0f), 0.0f, 0.92f);
                    v = std::clamp(v * 0.72f + 0.05f, 0.07f, 0.68f);
                }
                c.setHsvF(h, s, v, 1.0f);
                row[x] = c.rgba();
            }
        }
    }

    boxBlurSeparable(tex, kBlurRadius, kBlurPasses);
    return tex;
}

}  // namespace

AdaptiveBackdrop::AdaptiveBackdrop(bool vibrant, bool animateMotion)
    : vibrant_(vibrant),
      animateMotion_(animateMotion),
      frameBuffer_(kFrameWidth, kFrameHeight, QImage::Format_ARGB32_Premultiplied) {
    fromTexture_ = buildBlurredTexture(QImage(), vibrant_);
    targetTexture_ = fromTexture_;
}

QVector<QColor> AdaptiveBackdrop::extractColors(const QImage& image, bool vibrant) {
    const auto defaults = fallbackPalette(vibrant);
    if (image.isNull()) {
        return QVector<QColor>(defaults.begin(), defaults.end());
    }

    const QImage sampled = image.convertToFormat(QImage::Format_ARGB32)
                               .scaled(24, 24, Qt::IgnoreAspectRatio,
                                       Qt::SmoothTransformation);

    struct Bin {
        double weight = 0.0;
        double sumR = 0.0;
        double sumG = 0.0;
        double sumB = 0.0;
    };
    constexpr int kHueBins = 12;
    std::array<Bin, kHueBins + 1> bins{};
    double totalR = 0.0;
    double totalG = 0.0;
    double totalB = 0.0;
    double totalWeight = 0.0;

    for (int y = 0; y < sampled.height(); ++y) {
        const auto* row = reinterpret_cast<const QRgb*>(sampled.constScanLine(y));
        for (int x = 0; x < sampled.width(); ++x) {
            const QColor c = QColor::fromRgba(row[x]);
            if (c.alpha() < 32) continue;

            float h = 0.0f;
            float s = 0.0f;
            float v = 0.0f;
            c.getHsvF(&h, &s, &v);

            const double weight = (0.25 + static_cast<double>(s)) *
                                  (0.25 + static_cast<double>(v));
            totalR += c.redF() * weight;
            totalG += c.greenF() * weight;
            totalB += c.blueF() * weight;
            totalWeight += weight;

            if (v < 0.08f || (v > 0.96f && s < 0.08f)) continue;

            const int binIndex = (s < 0.14f || h < 0.0f)
                ? kHueBins
                : std::clamp(static_cast<int>(h * kHueBins), 0, kHueBins - 1);
            Bin& bin = bins[static_cast<std::size_t>(binIndex)];
            bin.weight += weight;
            bin.sumR += c.redF() * weight;
            bin.sumG += c.greenF() * weight;
            bin.sumB += c.blueF() * weight;
        }
    }

    struct Candidate {
        int binIndex = 0;
        double weight = 0.0;
        QColor color;
    };
    QVector<Candidate> candidates;
    for (int i = 0; i < kHueBins; ++i) {
        const Bin& b = bins[static_cast<std::size_t>(i)];
        if (b.weight <= 0.0) continue;
        const QColor avg = QColor::fromRgbF(b.sumR / b.weight,
                                            b.sumG / b.weight,
                                            b.sumB / b.weight);
        candidates.push_back({i, b.weight, normalizeOrbColor(avg, false, vibrant)});
    }
    std::sort(candidates.begin(), candidates.end(),
              [](const Candidate& a, const Candidate& b) {
                  return a.weight > b.weight;
              });

    QVector<QColor> result;
    result.reserve(5);
    for (const Candidate& cand : candidates) {
        result.push_back(cand.color);
        if (result.size() == 5) break;
    }

    if (result.isEmpty()) {
        QColor base;
        if (totalWeight > 0.0) {
            base = QColor::fromRgbF(totalR / totalWeight,
                                    totalG / totalWeight,
                                    totalB / totalWeight);
        } else if (bins[kHueBins].weight > 0.0) {
            const Bin& nb = bins[kHueBins];
            base = QColor::fromRgbF(nb.sumR / nb.weight,
                                    nb.sumG / nb.weight,
                                    nb.sumB / nb.weight);
        } else {
            return QVector<QColor>(defaults.begin(), defaults.end());
        }
        result.push_back(normalizeOrbColor(base, true, vibrant));
    }

    const QColor anchor = result.first();
    float anchorH = 0.0f;
    float anchorS = 0.0f;
    float anchorV = 0.0f;
    anchor.getHsvF(&anchorH, &anchorS, &anchorV);
    const bool grayscale = (anchorS < 0.14f);

    static constexpr float kHueOffsets[4] = {0.045f, -0.045f, 0.085f, -0.085f};
    static constexpr float kValScales[4] = {0.86f, 0.72f, 0.94f, 0.62f};
    int variantIdx = 0;
    while (result.size() < 5) {
        const float h = grayscale
            ? anchorH
            : std::fmod(anchorH + kHueOffsets[variantIdx % 4] + 1.0f, 1.0f);
        const float v = std::clamp(anchorV * kValScales[variantIdx % 4],
                                   vibrant ? 0.45f : 0.28f,
                                   vibrant ? 0.92f : 0.78f);
        const float s = grayscale
            ? anchorS
            : std::clamp(anchorS * (vibrant ? 0.98f : 0.95f),
                         vibrant ? 0.62f : 0.40f,
                         vibrant ? 0.98f : 0.88f);
        result.push_back(QColor::fromHsvF(h, s, v));
        ++variantIdx;
    }

    return result;
}

QImage AdaptiveBackdrop::currentBlendedTexture() const {
    if (blend_ >= 1.0 || fromTexture_.size() != targetTexture_.size()) {
        return targetTexture_;
    }
    if (blend_ <= 0.0) {
        return fromTexture_;
    }

    QImage out(targetTexture_.size(), QImage::Format_ARGB32);
    const qreal k = blend_;
    for (int y = 0; y < out.height(); ++y) {
        const auto* a = reinterpret_cast<const QRgb*>(fromTexture_.constScanLine(y));
        const auto* b = reinterpret_cast<const QRgb*>(targetTexture_.constScanLine(y));
        auto* dst = reinterpret_cast<QRgb*>(out.scanLine(y));
        for (int x = 0; x < out.width(); ++x) {
            const int r = qRound(qRed(a[x]) + (qRed(b[x]) - qRed(a[x])) * k);
            const int g = qRound(qGreen(a[x]) + (qGreen(b[x]) - qGreen(a[x])) * k);
            const int bl = qRound(qBlue(a[x]) + (qBlue(b[x]) - qBlue(a[x])) * k);
            dst[x] = qRgba(r, g, bl, 255);
        }
    }
    return out;
}

void AdaptiveBackdrop::setImage(const QImage& image, bool animate) {
    fromTexture_ = currentBlendedTexture();
    targetTexture_ = buildBlurredTexture(image, vibrant_);
    blend_ = animate ? 0.0 : 1.0;
    cacheDirty_ = true;
}

bool AdaptiveBackdrop::tick(qreal dtSeconds, bool playing, bool animateMotion) {
    animateMotion_ = animateMotion;
    const bool wasTransitioning = (blend_ < 1.0);
    const qreal dt = std::clamp(dtSeconds, 0.0, 0.1);

    if (wasTransitioning) {
        blend_ = std::min(1.0, blend_ + dt / 0.45);
    }
    if (animateMotion) {
        phase_ += dt * (playing ? 1.0 : 0.35);
    }

    const bool changed = wasTransitioning || animateMotion;
    if (changed) {
        cacheDirty_ = true;
    }
    return changed;
}

bool AdaptiveBackdrop::isTransitioning() const {
    return blend_ < 1.0;
}

void AdaptiveBackdrop::composeFrame(bool animateMotion) const {
    if (frameBuffer_.size() != QSize(kFrameWidth, kFrameHeight)) {
        frameBuffer_ = QImage(kFrameWidth, kFrameHeight, QImage::Format_ARGB32_Premultiplied);
    }
    frameBuffer_.fill(vibrant_ ? QColor(10, 13, 22) : QColor(8, 10, 16));

    const QImage tex = currentBlendedTexture();
    QPainter p(&frameBuffer_);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);

    const qreal cx = kFrameWidth / 2.0;
    const qreal cy = kFrameHeight / 2.0;
    const qreal baseSpan = std::max<qreal>(kFrameWidth, kFrameHeight);

    const qreal dx = animateMotion ? std::sin(phase_ * 0.21) * 8.0 : 0.0;
    const qreal dy = animateMotion ? std::cos(phase_ * 0.17) * 5.0 : 0.0;
    const qreal angle1 = animateMotion ? std::sin(phase_ * 0.13) * 7.0 : 0.0;
    const qreal scale1 = animateMotion ? 1.35 : 1.22;

    {
        p.save();
        p.translate(cx + dx, cy + dy);
        p.rotate(angle1);
        const qreal half1 = baseSpan * scale1 * 0.5;
        p.drawImage(QRectF(-half1, -half1, half1 * 2.0, half1 * 2.0), tex);
        p.restore();
    }

    {
        p.save();
        p.setOpacity(animateMotion ? 0.30 : 0.26);
        p.translate(cx - dx * 0.8, cy - dy * 0.8);
        p.rotate(180.0 - (animateMotion ? std::sin(phase_ * 0.13) * 5.0 : 0.0));
        const qreal half2 = baseSpan * (animateMotion ? 1.40 : 1.28) * 0.5;
        p.drawImage(QRectF(-half2, -half2, half2 * 2.0, half2 * 2.0), tex);
        p.restore();
    }

    QLinearGradient scrim(0.0, 0.0, 0.0, kFrameHeight);
    scrim.setColorAt(0.0, vibrant_ ? QColor(6, 8, 14, 15) : QColor(6, 8, 14, 40));
    scrim.setColorAt(1.0, vibrant_ ? QColor(5, 7, 12, 85) : QColor(5, 7, 12, 130));
    p.fillRect(frameBuffer_.rect(), scrim);
}

void AdaptiveBackdrop::paint(QPainter& painter, const QRect& widgetRect,
                             const QRect& dirtyRect) const {
    if (widgetRect.isEmpty()) return;
    const QRect clip = dirtyRect.isValid() ? dirtyRect.intersected(widgetRect) : widgetRect;
    if (clip.isEmpty()) return;

    painter.save();
    painter.setClipRect(clip);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

    if (animateMotion_) {
        composeFrame(true);
        painter.drawImage(widgetRect, frameBuffer_);
        painter.restore();
        return;
    }

    if (cacheDirty_ || cachedSize_ != widgetRect.size() || cachedPixmap_.isNull()) {
        composeFrame(false);
        cachedSize_ = widgetRect.size();
        cachedPixmap_ = QPixmap(cachedSize_);
        QPainter cachePainter(&cachedPixmap_);
        cachePainter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        cachePainter.drawImage(QRect(QPoint(0, 0), cachedSize_), frameBuffer_);
        cacheDirty_ = false;
    }

    painter.drawPixmap(clip, cachedPixmap_, clip.translated(-widgetRect.topLeft()));
    painter.restore();
}
