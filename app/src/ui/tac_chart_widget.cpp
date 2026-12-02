#include "tac_chart_widget.hpp"

#include <QPainter>
#include <QPainterPath>
#include <QPaintEvent>
#include <QPen>
#include <QPolygonF>

#include <algorithm>
#include <cmath>
#include <limits>

namespace ines::ui {

namespace {

double nice_step(double range, int target_ticks) {
    if (range <= 0.0 || target_ticks <= 0) {
        return 10.0;
    }
    const double rough = range / static_cast<double>(target_ticks);
    const double mag = std::pow(10.0, std::floor(std::log10(rough)));
    const double norm = rough / mag;
    double step_norm = 1.0;
    if (norm <= 1.0) {
        step_norm = 1.0;
    } else if (norm <= 2.0) {
        step_norm = 2.0;
    } else if (norm <= 5.0) {
        step_norm = 5.0;
    } else {
        step_norm = 10.0;
    }
    return step_norm * mag;
}

QColor severity_color(const std::optional<ines::ai::TwinSurveillanceReport>& report) {
    if (!report.has_value()) {
        return QColor(13, 148, 136); // Teal when observed samples are plotted prior to diagnosis
    }
    if (report->severity == "CRITICAL") {
        return QColor(220, 38, 38); // Red
    }
    if (report->severity == "WARNING") {
        return QColor(217, 119, 6); // Amber
    }
    return QColor(22, 163, 74); // Green (INFO)
}

QString severity_legend_label(const std::optional<ines::ai::TwinSurveillanceReport>& report) {
    if (!report.has_value()) {
        return QStringLiteral("CT observé");
    }
    return QStringLiteral("CT observé (%1)").arg(QString::fromStdString(report->severity));
}

} // namespace

TacChartWidget::TacChartWidget(QWidget* parent)
    : QWidget(parent) {
    setMinimumSize(420, 260);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setAutoFillBackground(false);
}

void TacChartWidget::set_curves(
    const ines::ai::TwinExpectedProfile& expected,
    const std::vector<ines::ai::TacSample>& observed,
    const std::optional<ines::ai::TwinSurveillanceReport>& report) {
    expected_ = expected;
    observed_ = observed;
    std::stable_sort(observed_.begin(), observed_.end(), [](const auto& a, const auto& b) {
        return a.time_s < b.time_s;
    });
    report_ = report;
    has_data_ = !expected_.times_s.empty() && expected_.times_s.size() == expected_.expected_hu.size();
    update();
}

void TacChartWidget::clear() {
    has_data_ = false;
    expected_ = {};
    observed_.clear();
    report_.reset();
    update();
}

QSize TacChartWidget::minimumSizeHint() const {
    return QSize(420, 260);
}

QSize TacChartWidget::sizeHint() const {
    return QSize(680, 320);
}

void TacChartWidget::paintEvent(QPaintEvent* event) {
    Q_UNUSED(event);

    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QRectF outer = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    p.setPen(QPen(QColor(203, 213, 225), 1.0));
    p.setBrush(QColor(255, 255, 255));
    p.drawRoundedRect(outer, 8.0, 8.0);

    if (!has_data_) {
        p.setPen(QColor(100, 116, 139));
        QFont f = font();
        f.setPointSize(10);
        p.setFont(f);
        p.drawText(
            outer.adjusted(20.0, 20.0, -20.0, -20.0),
            Qt::AlignCenter | Qt::TextWordWrap,
            QStringLiteral("Aucune courbe TAC disponible.\n"
                           "Utilisez un bouton de simulation, importez un CSV (t,HU) ou cliquez sur « Analyser la courbe CT »."));
        return;
    }

    // Reserve margins for title/legend at top, Y-axis on left, X-axis at bottom
    const qreal left_margin = 68.0;
    const qreal right_margin = 22.0;
    const qreal top_margin = 44.0;
    const qreal bottom_margin = 46.0;

    const QRectF plot(
        left_margin,
        top_margin,
        std::max(40.0, outer.width() - left_margin - right_margin),
        std::max(40.0, outer.height() - top_margin - bottom_margin));

    // Compute axis bounds
    double min_t = expected_.times_s.front();
    double max_t = expected_.times_s.back();
    double min_hu = 0.0;
    double max_hu = 100.0;

    for (double hu : expected_.expected_hu) {
        max_hu = std::max(max_hu, hu * 1.20);
        min_hu = std::min(min_hu, hu * 0.80);
    }
    for (const auto& s : observed_) {
        min_t = std::min(min_t, s.time_s);
        max_t = std::max(max_t, s.time_s);
        max_hu = std::max(max_hu, s.hu);
        min_hu = std::min(min_hu, s.hu);
    }

    if (max_t <= min_t) {
        max_t = min_t + 10.0;
    }
    min_t = std::max(0.0, std::floor(min_t));
    const double t_step = std::max(1.0, nice_step(max_t - min_t, 7));
    max_t = std::ceil(max_t / t_step) * t_step;

    min_hu = std::min(0.0, std::floor(min_hu / 50.0) * 50.0);
    const double hu_step = std::max(25.0, nice_step((max_hu * 1.08) - min_hu, 5));
    max_hu = std::ceil((max_hu * 1.08) / hu_step) * hu_step;
    if (max_hu <= min_hu) {
        max_hu = min_hu + 100.0;
    }

    auto x_px = [&](double t) -> qreal {
        return plot.left() + ((t - min_t) / (max_t - min_t)) * plot.width();
    };
    auto y_px = [&](double hu) -> qreal {
        return plot.bottom() - ((hu - min_hu) / (max_hu - min_hu)) * plot.height();
    };

    // Plot background
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(248, 250, 252));
    p.drawRect(plot);

    // Gridlines and tick labels
    QFont axis_font = font();
    axis_font.setPointSize(8);
    p.setFont(axis_font);

    for (double hu = min_hu; hu <= max_hu + 1e-6; hu += hu_step) {
        const qreal y = y_px(hu);
        p.setPen(QPen(QColor(226, 232, 240), 1.0));
        p.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));

        p.setPen(QColor(71, 85, 105));
        p.drawText(
            QRectF(6.0, y - 9.0, left_margin - 14.0, 18.0),
            Qt::AlignRight | Qt::AlignVCenter,
            QString::number(static_cast<int>(std::round(hu))));
    }

    for (double t = min_t; t <= max_t + 1e-6; t += t_step) {
        const qreal x = x_px(t);
        p.setPen(QPen(QColor(226, 232, 240), 1.0));
        p.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));

        p.setPen(QColor(71, 85, 105));
        p.drawText(
            QRectF(x - 24.0, plot.bottom() + 4.0, 48.0, 16.0),
            Qt::AlignCenter,
            QString::number(t, 'g', 4));
    }

    // Clip curves to plot area
    p.save();
    p.setClipRect(plot);

    // ±20% shaded envelope around expected Twin HU(t)
    QPolygonF envelope;
    const std::size_t n = expected_.times_s.size();
    envelope.reserve(static_cast<int>(n * 2));
    for (std::size_t i = 0; i < n; ++i) {
        envelope.append(QPointF(x_px(expected_.times_s[i]), y_px(expected_.expected_hu[i] * 1.20)));
    }
    for (std::size_t i = n; i > 0; --i) {
        const std::size_t idx = i - 1;
        envelope.append(QPointF(x_px(expected_.times_s[idx]), y_px(std::max(0.0, expected_.expected_hu[idx] * 0.80))));
    }
    p.setPen(QPen(QColor(37, 99, 235, 70), 1.0, Qt::DashLine));
    p.setBrush(QColor(37, 99, 235, 36));
    p.drawPolygon(envelope);

    // Vertical guide helper
    auto draw_guide = [&](double t_val, const QColor& color, Qt::PenStyle style, const QString& tag, qreal y_offset) {
        if (t_val < min_t || t_val > max_t) {
            return;
        }
        const qreal gx = x_px(t_val);
        p.setPen(QPen(color, 1.4, style));
        p.drawLine(QPointF(gx, plot.top()), QPointF(gx, plot.bottom()));

        QFont tag_font = axis_font;
        tag_font.setBold(true);
        p.setFont(tag_font);
        const QString full_tag = QStringLiteral("%1 (%2s)").arg(tag, QString::number(t_val, 'f', 1));
        const QFontMetrics fm(tag_font);
        const int tw = fm.horizontalAdvance(full_tag) + 8;
        qreal tx = gx + 4.0;
        if (tx + tw > plot.right()) {
            tx = gx - tw - 4.0;
        }
        const QRectF tag_rect(tx, plot.top() + 4.0 + y_offset, tw, 16.0);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 255, 255, 215));
        p.drawRoundedRect(tag_rect, 3.0, 3.0);
        p.setPen(color);
        p.drawText(tag_rect, Qt::AlignCenter, full_tag);
    };

    // Expected BAT / TTP guide lines
    draw_guide(expected_.expected_bat_s, QColor(99, 102, 241), Qt::DashLine, QStringLiteral("BAT att."), 0.0);
    draw_guide(expected_.expected_ttp_s, QColor(29, 78, 216), Qt::DashLine, QStringLiteral("TTP att."), 18.0);

    const QColor obs_color = severity_color(report_);

    // Observed BAT / TTP guide lines if diagnosis is available
    if (report_.has_value()) {
        if (report_->observed_bat_s.has_value()) {
            draw_guide(*report_->observed_bat_s, obs_color, Qt::DotLine, QStringLiteral("BAT obs."), 36.0);
        }
        draw_guide(report_->observed_ttp_s, obs_color.darker(115), Qt::DotLine, QStringLiteral("TTP obs."), 54.0);
    }

    // Blue expected Twin HU(t) curve
    QPainterPath expected_path;
    expected_path.moveTo(x_px(expected_.times_s[0]), y_px(expected_.expected_hu[0]));
    for (std::size_t i = 1; i < n; ++i) {
        expected_path.lineTo(x_px(expected_.times_s[i]), y_px(expected_.expected_hu[i]));
    }
    p.setPen(QPen(QColor(37, 99, 235), 2.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    p.drawPath(expected_path);

    // Observed CT scanner polyline and data point markers
    if (!observed_.empty()) {
        if (observed_.size() >= 2) {
            QPainterPath obs_path;
            obs_path.moveTo(x_px(observed_[0].time_s), y_px(observed_[0].hu));
            for (std::size_t i = 1; i < observed_.size(); ++i) {
                obs_path.lineTo(x_px(observed_[i].time_s), y_px(observed_[i].hu));
            }
            p.setPen(QPen(obs_color, 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPath(obs_path);
        }

        for (const auto& sample : observed_) {
            const QPointF pt(x_px(sample.time_s), y_px(sample.hu));
            p.setPen(QPen(QColor(255, 255, 255), 1.5));
            p.setBrush(obs_color);
            p.drawEllipse(pt, 4.2, 4.2);
        }
    }

    p.restore();

    // Axes frame
    p.setPen(QPen(QColor(100, 116, 139), 1.2));
    p.drawLine(plot.bottomLeft(), plot.bottomRight());
    p.drawLine(plot.topLeft(), plot.bottomLeft());

    // Axis titles
    QFont title_font = font();
    title_font.setPointSize(9);
    title_font.setBold(true);
    p.setFont(title_font);
    p.setPen(QColor(30, 41, 59));
    p.drawText(
        QRectF(plot.left(), plot.bottom() + 22.0, plot.width(), 20.0),
        Qt::AlignCenter,
        QStringLiteral("Temps (s)"));

    p.save();
    p.translate(16.0, plot.center().y());
    p.rotate(-90.0);
    p.drawText(
        QRectF(-plot.height() / 2.0, -10.0, plot.height(), 20.0),
        Qt::AlignCenter,
        QStringLiteral("Atténuation (UH)"));
    p.restore();

    // Compact legend bar at top
    QFont legend_font = font();
    legend_font.setPointSize(8);
    p.setFont(legend_font);
    const QFontMetrics lfm(legend_font);

    qreal lx = plot.left() + 4.0;
    const qreal ly = 14.0;

    auto draw_legend_item = [&](const QString& text, auto draw_swatch) {
        draw_swatch(lx, ly);
        p.setPen(QColor(51, 65, 85));
        const int w = lfm.horizontalAdvance(text);
        p.drawText(QRectF(lx + 22.0, ly - 2.0, w + 4.0, 18.0), Qt::AlignLeft | Qt::AlignVCenter, text);
        lx += 22.0 + w + 16.0;
    };

    draw_legend_item(QStringLiteral("Jumeau HU(t)"), [&](qreal x, qreal y) {
        p.setPen(QPen(QColor(37, 99, 235), 2.5));
        p.drawLine(QPointF(x, y + 7.0), QPointF(x + 16.0, y + 7.0));
    });

    draw_legend_item(QStringLiteral("Enveloppe ±20 %"), [&](qreal x, qreal y) {
        p.setPen(QPen(QColor(37, 99, 235, 90), 1.0, Qt::DashLine));
        p.setBrush(QColor(37, 99, 235, 45));
        p.drawRect(QRectF(x, y + 2.0, 16.0, 10.0));
    });

    draw_legend_item(severity_legend_label(report_), [&](qreal x, qreal y) {
        p.setPen(QPen(obs_color, 2.0));
        p.drawLine(QPointF(x, y + 7.0), QPointF(x + 16.0, y + 7.0));
        p.setPen(QPen(Qt::white, 1.0));
        p.setBrush(obs_color);
        p.drawEllipse(QPointF(x + 8.0, y + 7.0), 3.5, 3.5);
    });

    if (lx + 90.0 < outer.right()) {
        draw_legend_item(QStringLiteral("BAT / TTP"), [&](qreal x, qreal y) {
            p.setPen(QPen(QColor(99, 102, 241), 1.5, Qt::DashLine));
            p.drawLine(QPointF(x + 8.0, y + 1.0), QPointF(x + 8.0, y + 13.0));
        });
    }
}

} // namespace ines::ui
