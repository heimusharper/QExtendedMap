#pragma once
#include "xyztilesource.h"
#include "projection.h"
#include <QPainter>
#include <cmath>

// Synthetic relief evaluated at pixel centers in geographic coordinates.
class ReliefSource : public qem::XyzTileSource {
public:
    explicit ReliefSource(bool contours = false) : contours(contours) {}
    Generator generator() const override
    {
        using qem::Mercator;
        const Mercator crs(projection() == WebMercator ? Mercator::Model::Web
                                                       : Mercator::Model::Ellipsoidal);
        return [crs, contours = contours, heights = projection() == EllipsoidalMercator](int z, int x, int y) {
            const double pixels = std::ldexp(256., z);
            const double step = *crs.horizontalPeriod() / pixels;
            const double half = *crs.horizontalPeriod() / 2;
            QImage image(256, 256, QImage::Format_ARGB32_Premultiplied);
            const QRgb colors[] = {0xff94c6d4, 0xffafd9e2, 0xffc7e6eb, 0xfff6eccb,
                                  0xffe6ebce, 0xffd0e1bd, 0xffb5d3aa, 0xff95c3a2, 0xff71ae93};
            const QRgb elevations[] = {0xff649ebf, 0xff8dbdd3, 0xffb7d8df, 0xfff8ebbb,
                                       0xffe6d396, 0xffd0b179, 0xffbc8e60, 0xffaa7858, 0xff80573f};
            for (int j = 0; j < 256; ++j) {
                auto *line = reinterpret_cast<QRgb *>(image.scanLine(j));
                const double lat = crs.inverse({0, half - (256.*y + j + .5)*step}).latitude();
                const double v = (lat - 60) * 25;
                for (int i = 0; i < 256; ++i) {
                    const double u = (360 * ((256.*x + i + .5) / pixels) - 210) * 12.5;
                    const double h = std::sin(u + .7*std::sin(v)) + std::cos(v - u*.35)
                        + .46*std::cos(2*u + 3*v) + .21*std::sin(5*u - 4*v)
                        + .09*std::cos(13*u + 9*v) + .04*std::sin(23*v - 17*u);
                    const double level = 3.2 + h * 2.35;
                    if (contours) {
                        // Transparent isolines follow the color breaks in the base raster.
                        const double distance = std::min(std::abs(level - 3), std::abs(level - 6));
                        const double thickness = qBound(.025, 18000. / pixels, .18);
                        line[i] = level > .5 && level < 8.5 && distance < thickness
                            ? 0xff20505b : 0;
                    } else {
                        line[i] = (heights ? elevations : colors)[qBound(0, int(level), 8)];
                    }
                }
            }
            const auto ref = *crs.forward({60, 30});
            const QPointF mark((ref.x()+half)/step - 256.*x, (half-ref.y())/step - 256.*y);
            QPainter painter(&image);
            if (contours) {
                // Leave the raster's reference dot unobstructed.
                painter.setCompositionMode(QPainter::CompositionMode_Clear);
                painter.setPen(Qt::NoPen);
                painter.setBrush(Qt::black);
                painter.drawEllipse(mark, 11, 11);
                painter.end();
                return image;
            }
            painter.setPen(QColor(21, 60, 72, 90));
            painter.drawLine(0, 0, 255, 0);
            painter.drawLine(0, 0, 0, 255);
            painter.setPen(QColor("#264d54"));
            painter.drawText(10, heights ? 242 : 21, QString("%1 / %2 / %3").arg(z).arg(x).arg(y));
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(QPen(Qt::white, 3));
            painter.setBrush(QColor("#d64a2f"));
            painter.drawEllipse(mark, 8, 8);
            painter.end();
            return image;
        };
    }
private:
    const bool contours;
};
