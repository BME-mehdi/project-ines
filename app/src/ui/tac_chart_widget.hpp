#pragma once

#include <QWidget>

#include <optional>
#include <vector>

#include "patient_digital_twin.hpp"

namespace ines::ui {

/**
 * @brief Custom QPainter chart displaying the Digital Twin expected arterial TAC HU(t)
 *        curve, its ±20% tolerance envelope, BAT/TTP vertical guide lines, and observed
 *        CT scanner attenuation samples colored by surveillance severity.
 */
class TacChartWidget : public QWidget {
    Q_OBJECT

public:
    explicit TacChartWidget(QWidget* parent = nullptr);

    /**
     * @brief Updates the displayed expected curve, observed CT samples, and optional diagnostic report.
     */
    void set_curves(
        const ines::ai::TwinExpectedProfile& expected,
        const std::vector<ines::ai::TacSample>& observed,
        const std::optional<ines::ai::TwinSurveillanceReport>& report = std::nullopt);

    /**
     * @brief Clears all curve data and restores the empty placeholder state.
     */
    void clear();

    QSize minimumSizeHint() const override;
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    bool has_data_ = false;
    ines::ai::TwinExpectedProfile expected_{};
    std::vector<ines::ai::TacSample> observed_{};
    std::optional<ines::ai::TwinSurveillanceReport> report_{};
};

} // namespace ines::ui
