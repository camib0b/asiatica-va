#pragma once

#include <QProgressBar>

/// Determinate export progress with percentage text that stays readable on
/// both the dark fill and the light track. QProgressBar draws one text color,
/// so a dark percent sits on the dark chunk as soon as the fill reaches it.
class ExportProgressBar final : public QProgressBar {
    Q_OBJECT

public:
    explicit ExportProgressBar(QWidget* parent = nullptr);

    static QColor trackColor();
    static QColor fillColor();
    static QColor textOnTrackColor();
    static QColor textOnFillColor();

protected:
    void paintEvent(QPaintEvent* event) override;
};
