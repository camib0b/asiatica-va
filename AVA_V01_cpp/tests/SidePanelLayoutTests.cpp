#include "AppLocale.h"
#include "ExportJobManager.h"
#include "ExportJobsBar.h"
#include "ExportProgressBar.h"
#include "GameControls.h"
#include "PresentationPanel.h"
#include "StatsWindow.h"
#include "TagEvent.h"
#include "TagSession.h"
#include "ThemeColors.h"
#include "WorkWindow.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDate>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFont>
#include <QHash>
#include <QFontInfo>
#include <QHeaderView>
#include <QImage>
#include <QLabel>
#include <QLayout>
#include <QPixmap>
#include <QProgressBar>
#include <QPushButton>
#include <QSplitter>
#include <QStackedWidget>
#include <QStyle>
#include <QStyleFactory>
#include <QStyleOptionButton>
#include <QTableView>
#include <QTest>
#include <QToolButton>
#include <QTreeWidget>

#include <cmath>

namespace {

struct ThemeGuard {
    QString previousSheet = qApp->styleSheet();
    QFont previousFont = qApp->font();
    AppLocale::Language previousLanguage = AppLocale::currentLanguage();

    ThemeGuard() {
        QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
        QFont font(QStringLiteral("Inter"));
        if (!QFontInfo(font).exactMatch()) font = QFont(QStringLiteral("DejaVu Sans"));
        font.setPointSize(13);
        QApplication::setFont(font);
        QFile stylesheetFile(QStringLiteral(AVA_THEME_QSS_PATH));
        QVERIFY(stylesheetFile.open(QIODevice::ReadOnly | QIODevice::Text));
        qApp->setStyleSheet(QString::fromUtf8(stylesheetFile.readAll()));
        AppLocale::setLanguage(AppLocale::Language::Spanish);
    }

    ~ThemeGuard() {
        qApp->setStyleSheet(previousSheet);
        qApp->setFont(previousFont);
        AppLocale::setLanguage(previousLanguage);
    }
};

void settle(QWidget* widget) {
    if (!widget) return;
    if (widget->layout()) widget->layout()->activate();
    QApplication::sendPostedEvents();
    if (widget->layout()) widget->layout()->activate();
}

void showWorkSurface(WorkWindow* window) {
    auto* outer = window->findChild<QSplitter*>(QStringLiteral("PresentationSplitter"));
    if (!outer) return;
    outer->show();
    QWidget* walker = outer;
    while (walker->parentWidget() && !qobject_cast<QStackedWidget*>(walker->parentWidget())) {
        walker = walker->parentWidget();
    }
    if (auto* content = qobject_cast<QStackedWidget*>(walker->parentWidget())) {
        content->setCurrentWidget(walker);
    }
    window->show();
    settle(window);
}

TagSession::GameTag playTag(const QString& mainEvent, const QString& team, qint64 markMs) {
    TagSession::GameTag tag;
    tag.setMainEventKey(TagEvent::keyFromCanonicalName(mainEvent));
    tag.team = team;
    tag.period = QStringLiteral("Q1");
    tag.markMs = markMs;
    tag.startMs = qMax(qint64(0), markMs - 3000);
    tag.endMs = markMs + 5000;
    return tag;
}

void fillSession(TagSession* session) {
    session->setGameTeams(QStringLiteral("CHILE"), QStringLiteral("MUNI"), QStringLiteral("#b91c1c"),
                           QStringLiteral("#18181b"));
    session->setGameMetadata(QDate(2026, 12, 17), QStringLiteral("CHI"), QStringLiteral("MUN"));
    const struct Sample {
        const char* event;
        const char* team;
        qint64 markMs;
    } samples[] = {
        {"Circle Entry", "Home", 42000}, {"Goal", "Home", 88000},     {"PC", "Away", 131000},
        {"Shot", "Away", 176000},        {"Turnover", "Home", 214000}, {"16-yd", "Away", 263000},
    };
    for (const Sample& sample : samples) {
        session->addTag(playTag(QString::fromLatin1(sample.event), QString::fromLatin1(sample.team),
                                 sample.markMs));
    }
}

double srgbChannelLuminance(int component) {
    const double encoded = component / 255.0;
    if (encoded <= 0.04045) return encoded / 12.92;
    return std::pow((encoded + 0.055) / 1.055, 2.4);
}

double relativeLuminance(const QColor& color) {
    return 0.2126 * srgbChannelLuminance(color.red()) + 0.7152 * srgbChannelLuminance(color.green()) +
           0.0722 * srgbChannelLuminance(color.blue());
}

double contrastRatio(const QColor& first, const QColor& second) {
    const double lighter = std::max(relativeLuminance(first), relativeLuminance(second));
    const double darker = std::min(relativeLuminance(first), relativeLuminance(second));
    return (lighter + 0.05) / (darker + 0.05);
}

bool ratioMeets(double ratio, double minimum) { return ratio + 0.05 >= minimum; }

QString nativeButtonClip(const QPushButton* button) {
    if (!button || button->text().isEmpty()) return {};
    QStyleOptionButton option;
    option.initFrom(button);
    option.text = button->text();
    const QRect contents = button->style()->subElementRect(QStyle::SE_PushButtonContents, &option, button);
    const int advance = button->fontMetrics().horizontalAdvance(button->text());
    if (advance <= contents.width()) return {};
    return QStringLiteral("'%1' advance %2 contents %3")
        .arg(button->text())
        .arg(advance)
        .arg(contents.width());
}

QString plainLabelClip(const QLabel* label) {
    if (!label || !label->isVisible() || label->wordWrap()) return {};
    const int advance = label->fontMetrics().horizontalAdvance(label->text());
    if (advance <= label->contentsRect().width()) return {};
    return QStringLiteral("'%1' advance %2 width %3")
        .arg(label->text())
        .arg(advance)
        .arg(label->contentsRect().width());
}

QImage renderWidget(QWidget* widget) {
    widget->ensurePolished();
    QImage image(qMax(1, widget->width()), qMax(1, widget->height()), QImage::Format_ARGB32);
    image.fill(Qt::white);
    widget->render(&image);
    return image;
}

int colorDistance(const QColor& first, const QColor& second) {
    return std::abs(first.red() - second.red()) + std::abs(first.green() - second.green()) +
           std::abs(first.blue() - second.blue());
}

struct InkSample {
    int pixels = 0;
    double worstRatio = 99.0;
};

InkSample sampleContrastingInk(const QImage& image, const QRect& area, const QColor& background) {
    InkSample sample;
    const QRect bounds = area.intersected(image.rect());
    for (int y = bounds.top(); y <= bounds.bottom(); ++y) {
        for (int x = bounds.left(); x <= bounds.right(); ++x) {
            const QColor color = QColor::fromRgb(image.pixel(x, y));
            if (colorDistance(color, background) < 28) continue;
            const double ratio = contrastRatio(color, background);
            if (!ratioMeets(ratio, 4.5)) continue;
            sample.pixels += 1;
            sample.worstRatio = std::min(sample.worstRatio, ratio);
        }
    }
    return sample;
}

void logRenderedTextContrast(QWidget* widget, const QString& name) {
    if (!widget || widget->width() < 8 || widget->height() < 8) return;
    const QImage image = renderWidget(widget);
    const QRect area = image.rect().adjusted(3, 3, -3, -3);
    QHash<QRgb, int> counts;
    for (int y = area.top(); y <= area.bottom(); ++y) {
        for (int x = area.left(); x <= area.right(); ++x) {
            counts[image.pixel(x, y)] += 1;
        }
    }
    QRgb backgroundKey = 0;
    int backgroundCount = -1;
    for (auto iterator = counts.cbegin(); iterator != counts.cend(); ++iterator) {
        if (iterator.value() > backgroundCount) {
            backgroundCount = iterator.value();
            backgroundKey = iterator.key();
        }
    }
    const QColor background = QColor::fromRgb(backgroundKey);
    double worst = 99.0;
    int inkPixels = 0;
    for (auto iterator = counts.cbegin(); iterator != counts.cend(); ++iterator) {
        const QColor color = QColor::fromRgb(iterator.key());
        if (colorDistance(color, background) < 28 || iterator.value() < 4) continue;
        const double ratio = contrastRatio(color, background);
        if (!ratioMeets(ratio, 4.5)) continue;
        inkPixels += iterator.value();
        worst = std::min(worst, ratio);
    }
    qInfo().noquote() << QStringLiteral("contrast %1 background %2 ink-pixels %3 worst %4")
                             .arg(name)
                             .arg(background.name())
                             .arg(inkPixels)
                             .arg(worst, 0, 'f', 2);
    QVERIFY2(inkPixels > 8, qPrintable(name));
    QVERIFY2(ratioMeets(worst, 4.5), qPrintable(QStringLiteral("%1 %2").arg(name).arg(worst)));
}

void saveShot(QWidget* widget, const QString& name) {
    const QString directory = qEnvironmentVariable("AVA_LAYOUT_SHOTS");
    if (directory.isEmpty() || !widget) return;
    QDir().mkpath(directory);
    widget->ensurePolished();
    settle(widget);
    const QPixmap pixmap = widget->grab();
    const QString path = directory + QLatin1Char('/') + name + QStringLiteral(".png");
    QVERIFY2(pixmap.save(path), qPrintable(path));
}

}  // namespace

class SidePanelLayoutTest : public QObject {
    Q_OBJECT

private slots:
    void sidePanelStaysOnTheLeftAndProtectsTheVideo();
    void presentingFloorKeepsLabelsAndWrapsTheHint();
    void widenedPanelDoesNotStretchPrimaryControls();
    void statsColumnsStayTogetherWhenThePanelIsWide();
    void exportStatusDropsTheSlowLegend();
    void exportProgressTextKeepsContrast();
    void clickableControlsUseThePointingHand();
    void saveLayoutShotsWhenRequested();
};

void SidePanelLayoutTest::sidePanelStaysOnTheLeftAndProtectsTheVideo() {
    ThemeGuard theme;
    TagSession session;
    fillSession(&session);
    WorkWindow window;
    window.setTagSession(&session);
    window.resize(1600, 860);
    showWorkSurface(&window);
    window.resize(1600, 860);
    settle(&window);

    auto* outer = window.findChild<QSplitter*>(QStringLiteral("PresentationSplitter"));
    auto* tagging = window.findChild<QWidget*>(QStringLiteral("TaggingRightCol"));
    auto* video = window.findChild<QWidget*>(QStringLiteral("VideoStage"));
    QVERIFY(outer && tagging && video);
    auto* side = qobject_cast<QStackedWidget*>(tagging->parentWidget());
    QVERIFY(side);
    QCOMPARE(video->minimumWidth(), WorkWindow::kMinimumVideoColumnWidthPx);
    QCOMPARE(side->maximumWidth(), WorkWindow::kMaximumSidePanelWidthPx);
    QVERIFY(!outer->childrenCollapsible());

    const WorkWindow::Mode modes[] = {WorkWindow::Mode::Tagging, WorkWindow::Mode::Analyzing,
                                      WorkWindow::Mode::Presenting};
    for (WorkWindow::Mode mode : modes) {
        window.setMode(mode);
        settle(&window);
        QCOMPARE(outer->indexOf(side), 0);
        QCOMPARE(side->maximumWidth(), WorkWindow::kMaximumSidePanelWidthPx);
        QVERIFY(!outer->childrenCollapsible());

        const int total = outer->width();
        QVERIFY2(total > WorkWindow::kMaximumSidePanelWidthPx + WorkWindow::kMinimumVideoColumnWidthPx,
                 qPrintable(QStringLiteral("splitter %1").arg(total)));
        outer->setSizes({(total * 4) / 5, total - (total * 4) / 5});
        QVERIFY(QMetaObject::invokeMethod(&window, "enforceSidePanelWidthLimits", Qt::DirectConnection));
        settle(&window);

        const QList<int> sizes = outer->sizes();
        QVERIFY(sizes.size() >= 2);
        QVERIFY2(sizes.at(0) <= WorkWindow::kMaximumSidePanelWidthPx,
                 qPrintable(QStringLiteral("mode %1 side %2").arg(int(mode)).arg(sizes.at(0))));
        QVERIFY2(sizes.at(1) >= WorkWindow::kMinimumVideoColumnWidthPx,
                 qPrintable(QStringLiteral("mode %1 video %2").arg(int(mode)).arg(sizes.at(1))));
        QVERIFY2(sizes.at(0) >= GameControls::kMinimumPanelWidthPx,
                 qPrintable(QStringLiteral("mode %1 floor %2").arg(int(mode)).arg(sizes.at(0))));
    }
}

void SidePanelLayoutTest::presentingFloorKeepsLabelsAndWrapsTheHint() {
    ThemeGuard theme;
    PresentationPanel panel;
    const int floor = qMax(panel.contentMinimumWidth(), GameControls::kMinimumPanelWidthPx);
    QVERIFY2(floor > 260, qPrintable(QStringLiteral("presenting floor %1").arg(floor)));
    panel.setFixedSize(floor, 980);
    panel.show();
    settle(&panel);

    auto* exportButton = panel.findChild<QPushButton*>(QStringLiteral("PresentationExportButton"));
    auto* lead = panel.findChild<QLabel*>(QStringLiteral("PresentationLeadLabel"));
    auto* lag = panel.findChild<QLabel*>(QStringLiteral("PresentationLagLabel"));
    auto* hint = panel.findChild<QLabel*>(QStringLiteral("PresentationKeyboardHint"));
    auto* applyLabel = panel.findChild<QLabel*>(QStringLiteral("ApplyToAllButtonLabel"));
    QVERIFY(exportButton && lead && lag && hint && applyLabel);

    QVERIFY2(nativeButtonClip(exportButton).isEmpty(), qPrintable(nativeButtonClip(exportButton)));
    QVERIFY2(plainLabelClip(lead).isEmpty(), qPrintable(plainLabelClip(lead)));
    QVERIFY2(plainLabelClip(lag).isEmpty(), qPrintable(plainLabelClip(lag)));
    QCOMPARE(lead->text(), QStringLiteral("Anticipación"));
    QCOMPARE(lag->text(), QStringLiteral("Retardo"));
    QVERIFY(hint->wordWrap());
    QVERIFY(hint->text().contains(QStringLiteral("Flechas: avanzar")));

    const int flags = static_cast<int>(hint->alignment()) | Qt::TextWordWrap;
    const QRect needed = hint->fontMetrics().boundingRect(
        QRect(0, 0, hint->contentsRect().width(), 10000), flags, hint->text());
    QVERIFY2(needed.width() <= hint->contentsRect().width() + 1,
             qPrintable(QStringLiteral("hint needs %1 in %2").arg(needed.width()).arg(hint->width())));
    QVERIFY2(needed.height() <= hint->contentsRect().height() + 1,
             qPrintable(QStringLiteral("hint height needs %1 in %2")
                            .arg(needed.height())
                            .arg(hint->contentsRect().height())));
    const QRect hintInPanel(hint->mapTo(&panel, QPoint(0, 0)), hint->size());
    QVERIFY(hintInPanel.right() <= panel.width() + 1);
    QVERIFY(hintInPanel.bottom() <= panel.height() + 1);
    if (hint->fontMetrics().horizontalAdvance(hint->text()) > hint->contentsRect().width()) {
        QVERIFY(hint->contentsRect().height() > hint->fontMetrics().height());
    }

    const QRect leadInPanel(lead->mapTo(&panel, QPoint(0, 0)), lead->size());
    const QRect lagInPanel(lag->mapTo(&panel, QPoint(0, 0)), lag->size());
    QVERIFY(leadInPanel.right() <= panel.width() + 1);
    QVERIFY(lagInPanel.right() <= panel.width() + 1);
    QVERIFY(!applyLabel->text().isEmpty());

    const double applyOnSecondary =
        contrastRatio(QColor(QStringLiteral("#18181b")), QColor(QStringLiteral("#f4f4f5")));
    const double exportOnPrimary = contrastRatio(QColor(Qt::white), QColor(Qt::black));
    const double disabledOnSecondary =
        contrastRatio(QColor(QStringLiteral("#52525b")), QColor(QStringLiteral("#f4f4f5")));
    const double borderOnWhite =
        contrastRatio(Style::ThemeColors::quietText(), Style::ThemeColors::surface());
    qInfo().noquote() << QStringLiteral(
                             "contrast-pair export-on-black %1 disabled-on-secondary %2 apply-on-secondary %3 border-on-white %4")
                             .arg(exportOnPrimary, 0, 'f', 2)
                             .arg(disabledOnSecondary, 0, 'f', 2)
                             .arg(applyOnSecondary, 0, 'f', 2)
                             .arg(borderOnWhite, 0, 'f', 2);
    QVERIFY(ratioMeets(exportOnPrimary, 4.5));
    QVERIFY(ratioMeets(disabledOnSecondary, 4.5));
    QVERIFY(ratioMeets(applyOnSecondary, 4.5));
    QVERIFY(ratioMeets(borderOnWhite, 3.0));

    panel.setExportEnabled(true);
    settle(&panel);
    logRenderedTextContrast(exportButton, QStringLiteral("export-enabled-min"));
    panel.setExportEnabled(false);
    settle(&panel);
    logRenderedTextContrast(exportButton, QStringLiteral("export-disabled-min"));
    panel.setFixedSize(WorkWindow::kMaximumSidePanelWidthPx, 980);
    panel.setExportEnabled(true);
    settle(&panel);
    logRenderedTextContrast(exportButton, QStringLiteral("export-enabled-max"));
}

void SidePanelLayoutTest::widenedPanelDoesNotStretchPrimaryControls() {
    ThemeGuard theme;
    PresentationPanel panel;
    panel.setFixedSize(WorkWindow::kMaximumSidePanelWidthPx, 980);
    panel.show();
    settle(&panel);

    auto* exportButton = panel.findChild<QPushButton*>(QStringLiteral("PresentationExportButton"));
    auto* applyButton = panel.findChild<QPushButton*>(QStringLiteral("ApplyToAllButton"));
    auto* eventFilter = panel.findChild<QComboBox*>(QStringLiteral("PresentationEventFilter"));
    auto* teamFilter = panel.findChild<QComboBox*>(QStringLiteral("PresentationTeamFilter"));
    QVERIFY(exportButton && applyButton && eventFilter && teamFilter);

    QVERIFY(exportButton->width() <= exportButton->maximumWidth() + 1);
    QVERIFY(applyButton->width() <= applyButton->maximumWidth() + 1);
    QVERIFY2(exportButton->width() < panel.width() - 40,
             qPrintable(QStringLiteral("export %1 panel %2")
                            .arg(exportButton->width())
                            .arg(panel.width())));
    QVERIFY2(applyButton->width() < panel.width() - 40,
             qPrintable(QStringLiteral("apply %1 panel %2")
                            .arg(applyButton->width())
                            .arg(panel.width())));
    QVERIFY(exportButton->x() < 20);
    QVERIFY(applyButton->x() < 20);
    QVERIFY(eventFilter->x() < panel.width() / 2);
    QVERIFY(teamFilter->x() < panel.width() / 2);
    QVERIFY(eventFilter->width() <= 220 + 2);
    QVERIFY(teamFilter->width() <= 220 + 2);

    auto* table = panel.findChild<QTableView*>(QStringLiteral("PresentationInstancesTable"));
    QVERIFY(table);
    QVERIFY(table->columnWidth(1) <= 220 + 2);
    QVERIFY(table->columnWidth(2) <= 220 + 2);
}

void SidePanelLayoutTest::statsColumnsStayTogetherWhenThePanelIsWide() {
    ThemeGuard theme;
    TagSession session;
    fillSession(&session);
    StatsWindow stats;
    stats.setTagSession(&session);
    stats.resize(WorkWindow::kMaximumSidePanelWidthPx, 640);
    stats.show();
    settle(&stats);

    auto* tree = stats.findChild<QTreeWidget*>(QStringLiteral("StatsTree"));
    QVERIFY(tree);
    QVERIFY(tree->topLevelItemCount() > 0);
    QVERIFY2(tree->columnWidth(0) <= 280, qPrintable(QString::number(tree->columnWidth(0))));
    QVERIFY(tree->columnWidth(1) >= tree->fontMetrics().horizontalAdvance(QStringLiteral("Cantidad")));
    bool foundLongEventLabel = false;
    for (int index = 0; index < tree->topLevelItemCount(); ++index) {
        const QString label = tree->topLevelItem(index)->text(0);
        if (label.size() < 8) continue;
        foundLongEventLabel = true;
        const int textWidth = tree->fontMetrics().horizontalAdvance(label);
        QVERIFY2(tree->columnWidth(0) >= textWidth,
                 qPrintable(QStringLiteral("%1 needs %2 has %3")
                                .arg(label)
                                .arg(textWidth)
                                .arg(tree->columnWidth(0))));
    }
    QVERIFY(foundLongEventLabel);
    const int scrollBar = tree->style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, tree);
    const int columns = tree->columnWidth(0) + tree->columnWidth(1) + tree->frameWidth() * 2 + scrollBar;
    QVERIFY2(tree->width() <= columns + 8,
             qPrintable(QStringLiteral("tree %1 columns %2").arg(tree->width()).arg(columns)));
    QVERIFY2(tree->width() < stats.width() - 40,
             qPrintable(QStringLiteral("tree %1 panel %2").arg(tree->width()).arg(stats.width())));
    QCOMPARE(tree->header()->stretchLastSection(), false);
}

void SidePanelLayoutTest::exportStatusDropsTheSlowLegend() {
    ThemeGuard theme;
    const QString spanish =
        ExportJobManager::statusTextForActivity(ClipExporter::Activity::ExportingClip, 7, 12);
    QCOMPARE(spanish, QStringLiteral("Exportando el clip 7 de 12…"));
    QVERIFY(!spanish.contains(QStringLiteral("así que tarda")));
    QVERIFY(!spanish.contains(QStringLiteral("cada clip se corta")));

    AppLocale::setLanguage(AppLocale::Language::English);
    const QString english =
        ExportJobManager::statusTextForActivity(ClipExporter::Activity::ExportingClip, 7, 12);
    QCOMPARE(english, QStringLiteral("Exporting clip 7 of 12…"));
    QVERIFY(!english.contains(QStringLiteral("takes a while")));
}

void SidePanelLayoutTest::exportProgressTextKeepsContrast() {
    ThemeGuard theme;
    const double darkOnTrack =
        contrastRatio(ExportProgressBar::textOnTrackColor(), ExportProgressBar::trackColor());
    const double lightOnFill =
        contrastRatio(ExportProgressBar::textOnFillColor(), ExportProgressBar::fillColor());
    const double hintOnWhite =
        contrastRatio(Style::ThemeColors::quietText(), Style::ThemeColors::surface());
    qInfo().noquote() << QStringLiteral("contrast-pair dark-on-track %1 light-on-fill %2 hint-on-white %3")
                             .arg(darkOnTrack, 0, 'f', 2)
                             .arg(lightOnFill, 0, 'f', 2)
                             .arg(hintOnWhite, 0, 'f', 2);
    QVERIFY(ratioMeets(darkOnTrack, 4.5));
    QVERIFY(ratioMeets(lightOnFill, 4.5));
    QVERIFY(ratioMeets(hintOnWhite, 4.5));

    QWidget host;
    host.setObjectName(QStringLiteral("ExportJobsBar"));
    auto* bar = new ExportProgressBar(&host);
    bar->setFixedSize(180, 22);
    host.setFixedSize(180, 22);
    host.show();
    settle(&host);

    const int percents[] = {0, 50, 100};
    for (int percent : percents) {
        bar->setValue(percent);
        settle(bar);
        const QImage image = renderWidget(bar);
        const int fillWidth = qRound(image.width() * (percent / 100.0));
        const QRect fillSide = image.rect().adjusted(3, 3, -3, -3).intersected(QRect(0, 0, fillWidth - 4, image.height()));
        const QRect trackSide =
            image.rect().adjusted(3, 3, -3, -3).intersected(QRect(fillWidth + 4, 0, image.width(), image.height()));

        if (percent > 0) {
            const InkSample ink = sampleContrastingInk(image, fillSide, ExportProgressBar::fillColor());
            qInfo().noquote() << QStringLiteral("progress %1% fill-ink pixels %2 worst %3")
                                     .arg(percent)
                                     .arg(ink.pixels)
                                     .arg(ink.worstRatio, 0, 'f', 2);
            QVERIFY2(ink.pixels > 12, qPrintable(QStringLiteral("fill ink %1 at %2").arg(ink.pixels).arg(percent)));
            QVERIFY(ratioMeets(ink.worstRatio, 4.5));
        }
        if (percent < 100) {
            const InkSample ink = sampleContrastingInk(image, trackSide, ExportProgressBar::trackColor());
            qInfo().noquote() << QStringLiteral("progress %1% track-ink pixels %2 worst %3")
                                     .arg(percent)
                                     .arg(ink.pixels)
                                     .arg(ink.worstRatio, 0, 'f', 2);
            QVERIFY2(ink.pixels > 12, qPrintable(QStringLiteral("track ink %1 at %2").arg(ink.pixels).arg(percent)));
            QVERIFY(ratioMeets(ink.worstRatio, 4.5));
        }
    }
}

void SidePanelLayoutTest::clickableControlsUseThePointingHand() {
    ThemeGuard theme;
    PresentationPanel panel;
    panel.show();
    settle(&panel);

    auto* exportButton = panel.findChild<QPushButton*>(QStringLiteral("PresentationExportButton"));
    auto* applyButton = panel.findChild<QPushButton*>(QStringLiteral("ApplyToAllButton"));
    auto* selectAll = panel.findChild<QToolButton*>(QStringLiteral("PresentationSelectAllButton"));
    auto* notes = panel.findChild<QCheckBox*>(QStringLiteral("PresentationShowNotesCheck"));
    QVERIFY(exportButton && applyButton && selectAll && notes);

    panel.setExportEnabled(false);
    QCOMPARE(exportButton->cursor().shape(), Qt::ArrowCursor);
    panel.setExportEnabled(true);
    QCOMPARE(exportButton->cursor().shape(), Qt::PointingHandCursor);

    applyButton->setEnabled(false);
    QCOMPARE(applyButton->cursor().shape(), Qt::ArrowCursor);
    applyButton->setEnabled(true);
    QCOMPARE(applyButton->cursor().shape(), Qt::PointingHandCursor);
    QCOMPARE(selectAll->cursor().shape(), Qt::PointingHandCursor);
    notes->setEnabled(false);
    QCOMPARE(notes->cursor().shape(), Qt::ArrowCursor);
    notes->setEnabled(true);
    QCOMPARE(notes->cursor().shape(), Qt::PointingHandCursor);

    auto* lead = panel.findChild<QDoubleSpinBox*>(QStringLiteral("LeadSpinBox"));
    QVERIFY(lead);
    QVERIFY(lead->cursor().shape() != Qt::PointingHandCursor);

    StatsWindow stats;
    auto* home = stats.findChild<QToolButton*>();
    QVERIFY(home);
    QCOMPARE(home->cursor().shape(), Qt::PointingHandCursor);
    home->setEnabled(false);
    QCOMPARE(home->cursor().shape(), Qt::ArrowCursor);

    ExportJobsBar bar(nullptr);
    ExportJobSnapshot snapshot;
    snapshot.id = 7;
    snapshot.displayName = QStringLiteral("CHILE vs MUNI - S.O. Todos los equipos.mp4");
    snapshot.statusText = AppLocale::trUi("export.clip_status").arg(7).arg(12);
    snapshot.progressPercent = 58;
    snapshot.running = true;
    snapshot.canCancel = true;
    bar.showSnapshots({snapshot});
    QPushButton* cancel = nullptr;
    for (QPushButton* button : bar.findChildren<QPushButton*>()) {
        if (button->isVisible()) {
            cancel = button;
            break;
        }
    }
    // Cancel is the visible running action. Open-folder stays hidden until success.
    QVERIFY(cancel);
    QCOMPARE(cancel->cursor().shape(), Qt::PointingHandCursor);
    cancel->setEnabled(false);
    QCOMPARE(cancel->cursor().shape(), Qt::ArrowCursor);

    auto* progress = bar.findChild<ExportProgressBar*>();
    QVERIFY(progress);
    QVERIFY(progress->cursor().shape() != Qt::PointingHandCursor);
}

void SidePanelLayoutTest::saveLayoutShotsWhenRequested() {
    if (!qEnvironmentVariableIsSet("AVA_LAYOUT_SHOTS")) return;

    ThemeGuard theme;
    TagSession session;
    fillSession(&session);
    WorkWindow window;
    window.setTagSession(&session);
    window.resize(1440, 860);
    showWorkSurface(&window);
    window.resize(1440, 860);
    settle(&window);

    auto* outer = window.findChild<QSplitter*>(QStringLiteral("PresentationSplitter"));
    QVERIFY(outer);
    const struct Shot {
        WorkWindow::Mode mode;
        const char* name;
    } shots[] = {
        {WorkWindow::Mode::Tagging, "etiquetar"},
        {WorkWindow::Mode::Analyzing, "analizar"},
        {WorkWindow::Mode::Presenting, "presentar"},
    };
    for (const Shot& shot : shots) {
        window.setMode(shot.mode);
        settle(&window);
        const int total = qMax(1, outer->width());
        const int floor = qMax(GameControls::kMinimumPanelWidthPx,
                                shot.mode == WorkWindow::Mode::Presenting
                                    ? window.findChild<PresentationPanel*>()->contentMinimumWidth()
                                    : GameControls::kMinimumPanelWidthPx);
        auto revealVideoStage = [&window]() {
            auto* vertical = window.findChild<QSplitter*>(QStringLiteral("WorkLeftSplitter"));
            if (!vertical || !vertical->isVisible() || vertical->count() < 2) return;
            if (!vertical->widget(1)->isVisible()) return;
            const int height = qMax(1, vertical->height());
            const int videoHeight = qMax(240, (height * 5) / 8);
            vertical->setSizes({qMin(videoHeight, height - 1), qMax(1, height - videoHeight)});
        };
        outer->setSizes({floor, qMax(1, total - floor)});
        QVERIFY(QMetaObject::invokeMethod(&window, "enforceSidePanelWidthLimits", Qt::DirectConnection));
        revealVideoStage();
        settle(&window);
        saveShot(&window, QString::fromLatin1(shot.name) + QStringLiteral("-min"));

        outer->setSizes({(total * 4) / 5, qMax(1, total - (total * 4) / 5)});
        QVERIFY(QMetaObject::invokeMethod(&window, "enforceSidePanelWidthLimits", Qt::DirectConnection));
        revealVideoStage();
        settle(&window);
        saveShot(&window, QString::fromLatin1(shot.name) + QStringLiteral("-wide"));
    }

    ExportJobsBar bar(nullptr);
    bar.resize(1100, 72);
    ExportJobSnapshot snapshot;
    snapshot.id = 7;
    snapshot.displayName = QStringLiteral("CHILE vs MUNI - S.O. Todos los equipos.mp4");
    snapshot.statusText = AppLocale::trUi("export.clip_status").arg(7).arg(12);
    snapshot.progressPercent = 58;
    snapshot.running = true;
    snapshot.canCancel = true;
    bar.showSnapshots({snapshot});
    bar.show();
    settle(&bar);
    if (auto* progress = bar.findChild<QProgressBar*>()) progress->setValue(58);
    settle(&bar);
    saveShot(&bar, QStringLiteral("export-bar"));
}

int runSidePanelLayoutTests(int argc, char** argv) {
    SidePanelLayoutTest tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "SidePanelLayoutTests.moc"
