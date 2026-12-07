#include <gtest/gtest.h>

#include "UiTestSupport.h"
#include "ui/Controls.h"
#include "ui/Grouped.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>

#include <memory>

using namespace uitest;

namespace
{
    void PressKey(QWidget* widget, int key)
    {
        QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier, key == Qt::Key_Space ? QStringLiteral(" ") : QString{});
        QApplication::sendEvent(widget, &press);
        QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier, key == Qt::Key_Space ? QStringLiteral(" ") : QString{});
        QApplication::sendEvent(widget, &release);
    }

    void ClickAt(QWidget* widget, const QPoint& pos)
    {
        const QPointF global = widget->mapToGlobal(QPointF(pos));
        QMouseEvent press(QEvent::MouseButtonPress, QPointF(pos), global, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(widget, &press);
        QMouseEvent release(QEvent::MouseButtonRelease, QPointF(pos), global, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(widget, &release);
    }
}

//
// ToggleSwitch
//
TEST(ToggleSwitch, ClickToggles)
{
    ui::ToggleSwitch toggle;
    ShowOffscreen(&toggle);
    EXPECT_TRUE(toggle.isCheckable());
    EXPECT_FALSE(toggle.isChecked());
    toggle.click();
    EXPECT_TRUE(toggle.isChecked());
    toggle.click();
    EXPECT_FALSE(toggle.isChecked());
}

TEST(ToggleSwitch, SpaceToggles)
{
    ui::ToggleSwitch toggle;
    ShowOffscreen(&toggle);
    toggle.setFocus();
    PressKey(&toggle, Qt::Key_Space);
    EXPECT_TRUE(toggle.isChecked());
}

TEST(ToggleSwitch, DisabledDoesntToggle)
{
    ui::ToggleSwitch toggle;
    toggle.setEnabled(false);
    ShowOffscreen(&toggle);
    toggle.click();
    EXPECT_FALSE(toggle.isChecked());
}

TEST(ToggleSwitch, RoomForTheStateText)
{
    ui::ToggleSwitch withState;
    ui::ToggleSwitch withoutState;
    withoutState.SetShowsState(false);
    EXPECT_GT(withState.sizeHint().width(), withoutState.sizeHint().width());
    EXPECT_GE(withoutState.sizeHint().width(), 40);
    EXPECT_GE(withoutState.sizeHint().height(), 20);
}

TEST(ToggleSwitch, ReachableWithTab)
{
    ui::ToggleSwitch toggle;
    EXPECT_TRUE(toggle.focusPolicy() & Qt::TabFocus);
}

//
// SegmentedControl
//
TEST(SegmentedControl, ProgrammaticSelectionIsNotAnActivation)
{
    ui::SegmentedControl control;
    control.AddItem(QStringLiteral("One"), 1);
    control.AddItem(QStringLiteral("Two"), 2);

    int activated = 0;
    int changed = 0;
    QObject::connect(&control, &ui::ChoiceGroup::Activated, [&activated]() { ++activated; });
    QObject::connect(&control, &ui::ChoiceGroup::CurrentIndexChanged, [&changed]() { ++changed; });

    control.SetCurrentIndex(1);
    EXPECT_EQ(activated, 0);
    EXPECT_EQ(changed, 1);
    EXPECT_EQ(control.CurrentData().toInt(), 2);
}

TEST(SegmentedControl, InvalidIndexIsIgnored)
{
    ui::SegmentedControl control;
    control.AddItem(QStringLiteral("One"), 1);
    control.SetCurrentIndex(0);
    control.SetCurrentIndex(5);
    control.SetCurrentIndex(-7);
    EXPECT_EQ(control.CurrentIndex(), 0);
}

TEST(SegmentedControl, ArrowKeysActivate)
{
    ui::SegmentedControl control;
    control.AddItem(QStringLiteral("One"), 1);
    control.AddItem(QStringLiteral("Two"), 2);
    control.AddItem(QStringLiteral("Three"), 3);
    control.SetCurrentIndex(0);
    ShowOffscreen(&control);

    int activated = -1;
    QObject::connect(&control, &ui::ChoiceGroup::Activated, [&activated](int index) { activated = index; });

    auto buttons = control.findChildren<ui::ChoiceButton*>();
    ASSERT_EQ(buttons.size(), 3);
    buttons[0]->setFocus();
    PressKey(buttons[0], Qt::Key_Right);
    EXPECT_EQ(control.CurrentIndex(), 1);
    EXPECT_EQ(activated, 1);

    PressKey(buttons[1], Qt::Key_End);
    EXPECT_EQ(control.CurrentIndex(), 2);

    PressKey(buttons[2], Qt::Key_Home);
    EXPECT_EQ(control.CurrentIndex(), 0);

    // (at the edge: stays)
    PressKey(buttons[0], Qt::Key_Left);
    EXPECT_EQ(control.CurrentIndex(), 0);
}

TEST(SegmentedControl, OnlyTheSelectionIsInTheTabChain)
{
    ui::SegmentedControl control;
    control.AddItem(QStringLiteral("One"));
    control.AddItem(QStringLiteral("Two"));
    control.SetCurrentIndex(1);

    const auto buttons = control.findChildren<ui::ChoiceButton*>();
    ASSERT_EQ(buttons.size(), 2);
    EXPECT_FALSE(buttons[0]->focusPolicy() & Qt::TabFocus);
    EXPECT_TRUE(buttons[1]->focusPolicy() & Qt::TabFocus);
}

TEST(SegmentedControl, WiderWithLongerTexts)
{
    ui::SegmentedControl shortTexts;
    shortTexts.AddItem(QStringLiteral("A"));
    shortTexts.AddItem(QStringLiteral("B"));

    ui::SegmentedControl longTexts;
    longTexts.AddItem(QStringLiteral("A very long choice"));
    longTexts.AddItem(QStringLiteral("Another long choice"));

    EXPECT_GT(longTexts.sizeHint().width(), shortTexts.sizeHint().width());
}

TEST(SegmentedControl, FindData)
{
    ui::SegmentedControl control;
    control.AddItem(QStringLiteral("One"), 10);
    control.AddItem(QStringLiteral("Two"), 20);
    EXPECT_EQ(control.FindData(20), 1);
    EXPECT_EQ(control.FindData(30), -1);
    EXPECT_EQ(control.ItemText(0), QStringLiteral("One"));
}

//
// ElidedLabel
//
TEST(ElidedLabel, LongTextGetsATooltip)
{
    ui::ElidedLabel label;
    label.setText(QStringLiteral("A rather long title of a song which doesn't fit at all"));
    label.resize(80, 20);
    ShowOffscreen(&label);
    EXPECT_EQ(label.toolTip(), label.text());

    label.setText(QStringLiteral("Short"));
    label.resize(400, 20);
    Settle();
    EXPECT_TRUE(label.toolTip().isEmpty());
}

TEST(ElidedLabel, DoesntGrowWithTheText)
{
    ui::ElidedLabel label;
    label.setText(QStringLiteral("x"));
    const int narrow = label.minimumSizeHint().width();
    label.setText(QString(500, QLatin1Char('x')));
    EXPECT_LE(label.minimumSizeHint().width(), narrow + 2);
}

//
// GlyphButton
//
TEST(GlyphButton, GlyphChanges)
{
    ui::GlyphButton button(ui::Glyph::Play, 40, 18);
    EXPECT_EQ(button.GetGlyph(), ui::Glyph::Play);
    button.SetGlyph(ui::Glyph::Pause, false);
    EXPECT_EQ(button.GetGlyph(), ui::Glyph::Pause);
    EXPECT_EQ(button.sizeHint(), QSize(40, 40));
}

TEST(GlyphButton, DisabledDoesntClick)
{
    ui::GlyphButton button(ui::Glyph::Next, 40, 18);
    int clicks = 0;
    QObject::connect(&button, &QAbstractButton::clicked, [&clicks]() { ++clicks; });
    button.setEnabled(false);
    button.click();
    EXPECT_EQ(clicks, 0);
    button.setEnabled(true);
    button.click();
    EXPECT_EQ(clicks, 1);
}

//
// Slider, ComboBox, LevelBar
//
TEST(Slider, KeepsItsRange)
{
    ui::Slider slider(Qt::Horizontal);
    slider.setRange(0, 100);
    slider.setValue(150);
    EXPECT_EQ(slider.value(), 100);
    slider.setValue(-3);
    EXPECT_EQ(slider.value(), 0);
}

TEST(ComboBox, HeightOfAWindowsField)
{
    ui::ComboBox combo;
    combo.addItem(QStringLiteral("One"));
    EXPECT_GE(combo.sizeHint().height(), 30);
    EXPECT_LE(combo.sizeHint().height(), 40);
}

TEST(LevelBar, ValueIsKept)
{
    ui::LevelBar bar;
    bar.SetValue(0.4, false);
    ASSERT_TRUE(bar.Value().has_value());
    EXPECT_DOUBLE_EQ(*bar.Value(), 0.4);
    bar.SetValue(std::nullopt, false);
    EXPECT_FALSE(bar.Value().has_value());
}

//
// Row, HelpButton
//
TEST(Row, ClickOnTheRowTogglesItsSwitch)
{
    auto* toggle = new ui::ToggleSwitch;
    ui::Row row(QStringLiteral("Title"), toggle, QStringLiteral("Subtitle"));
    row.resize(500, 64);
    ShowOffscreen(&row);

    ClickAt(&row, QPoint(30, 32));
    EXPECT_TRUE(toggle->isChecked());
}

TEST(Row, ClickOnTheRowOfADisabledSwitchDoesNothing)
{
    auto* toggle = new ui::ToggleSwitch;
    toggle->setEnabled(false);
    ui::Row row(QStringLiteral("Title"), toggle);
    row.resize(500, 64);
    ShowOffscreen(&row);

    ClickAt(&row, QPoint(30, 32));
    EXPECT_FALSE(toggle->isChecked());
}

TEST(Row, NamesItsControl)
{
    auto* toggle = new ui::ToggleSwitch;
    ui::Row row(QStringLiteral("Require password"), toggle, QStringLiteral("Asked when connecting"));
    EXPECT_EQ(toggle->accessibleName(), QStringLiteral("Require password"));
    EXPECT_EQ(toggle->accessibleDescription(), QStringLiteral("Asked when connecting"));
}

TEST(Row, SubtitleHiddenWhenEmpty)
{
    ui::Row row(QStringLiteral("Title"), nullptr, QStringLiteral("Subtitle"));
    ShowOffscreen(&row);
    EXPECT_TRUE(row.Subtitle()->isVisible());
    row.SetSubtitle({});
    EXPECT_FALSE(row.Subtitle()->isVisible());
}

TEST(Row, LabelsNeverBecomeWindows)
{
    // (a subtitle shown before it had a parent: a window of its own for a moment, ~35 ms each)
    struct Watch
        : QObject
    {
        int windows{ 0 };

        bool eventFilter(QObject* watched, QEvent* event) override
        {
            if ((event->type() == QEvent::Show || event->type() == QEvent::WinIdChange) && watched->isWidgetType() &&
                static_cast<QWidget*>(watched)->isWindow())
            {
                ++windows;
            }
            return false;
        }
    } watch;
    qApp->installEventFilter(&watch);
    {
        ui::Row row(QStringLiteral("Title"), new ui::ToggleSwitch, QStringLiteral("Subtitle"));
        row.SetHelp(QStringLiteral("Help."));
        row.SetSubtitle(QStringLiteral("Another subtitle"));
        row.SetSubtitle({});
    }
    qApp->removeEventFilter(&watch);
    EXPECT_EQ(watch.windows, 0);
}

TEST(Row, CreatedQuickly)
{
    QWidget host;
    QElapsedTimer timer;
    timer.start();

    for (int i = 0; i < 100; ++i)
    {
        auto* row = new ui::Row(QStringLiteral("Title"), new ui::ToggleSwitch, QStringLiteral("A subtitle of a setting"));
        row->SetHelp(QStringLiteral("An explanation."));
        row->setParent(&host);
    }
    EXPECT_LT(timer.elapsed(), 300);
}

TEST(Row, HelpAddsAQuestionMark)
{
    ui::Row row(QStringLiteral("Exclusive mode"), new ui::ToggleSwitch);
    EXPECT_EQ(row.Help(), nullptr);

    row.SetHelp(QStringLiteral("Takes the device for itself."));
    ShowOffscreen(&row);
    ASSERT_NE(row.Help(), nullptr);
    EXPECT_TRUE(row.Help()->isVisible());
    EXPECT_EQ(row.Help()->HelpText(), QStringLiteral("Takes the device for itself."));
    EXPECT_EQ(row.Help()->Topic(), QStringLiteral("Exclusive mode"));
    EXPECT_EQ(row.Help()->accessibleName(), QStringLiteral("More about Exclusive mode"));

    // replaced, not added twice
    row.SetHelp(QStringLiteral("Other text."));
    EXPECT_EQ(row.findChildren<ui::HelpButton*>().size(), 1);

    row.SetHelp({});
    EXPECT_FALSE(row.Help()->isVisible());
}

TEST(Row, ClickOnTheHelpDoesntToggle)
{
    auto* toggle = new ui::ToggleSwitch;
    ui::Row row(QStringLiteral("Title"), toggle);
    row.SetHelp(QStringLiteral("An explanation."));
    row.resize(500, 64);
    ShowOffscreen(&row);

    ui::HelpButton* help = row.Help();
    ASSERT_NE(help, nullptr);
    ClickAt(help, QPoint(help->width() / 2, help->height() / 2));
    Settle();
    EXPECT_FALSE(toggle->isChecked());

    // (the flyout opened by the click)
    for (QWidget* top : QApplication::topLevelWidgets())
    {
        if (top->objectName() == QStringLiteral("HelpFlyout"))
        {
            top->close();
        }
    }
    Settle();
}

TEST(HelpButton, FlyoutShowsTheText)
{
    QWidget host;
    host.resize(400, 300);
    auto* help = new ui::HelpButton(QStringLiteral("Latency"), QStringLiteral("How much audio is kept in reserve."), &host);
    help->move(20, 20);
    ShowOffscreen(&host);

    QWidget* flyout = help->ShowFlyout();
    Settle();
    ASSERT_NE(flyout, nullptr);
    EXPECT_TRUE(flyout->isVisible());
    EXPECT_EQ(flyout->accessibleName(), QStringLiteral("Latency"));

    const auto labels = flyout->findChildren<QLabel*>();
    const bool hasText = std::any_of(labels.begin(), labels.end(),
        [](QLabel* label) { return label->text() == QStringLiteral("How much audio is kept in reserve."); });
    EXPECT_TRUE(hasText);

    // a long text wraps: not wider than the screen
    EXPECT_LT(flyout->width(), 600);
    flyout->close();
    Settle();
}

TEST(HelpButton, EscClosesTheFlyout)
{
    QWidget host;
    auto* help = new ui::HelpButton(QStringLiteral("Topic"), QStringLiteral("Text."), &host);
    ShowOffscreen(&host);

    QPointer<QWidget> flyout = help->ShowFlyout();
    Settle();
    ASSERT_TRUE(flyout);
    PressKey(flyout, Qt::Key_Escape);
    Settle();
    EXPECT_TRUE(!flyout || !flyout->isVisible());
}

TEST(HelpButton, OneFlyoutAtATime)
{
    QWidget host;
    auto* help = new ui::HelpButton(QStringLiteral("Topic"), QStringLiteral("Text."), &host);
    ShowOffscreen(&host);

    QPointer<QWidget> first = help->ShowFlyout();
    Settle();
    QPointer<QWidget> second = help->ShowFlyout();
    Settle();
    EXPECT_TRUE(!first || !first->isVisible());
    ASSERT_TRUE(second);
    EXPECT_TRUE(second->isVisible());
    second->close();
    Settle();
}

TEST(HelpButton, FlyoutStaysOnTheScreen)
{
    QWidget host;
    host.resize(200, 100);
    host.move(-150, -80);   // partly off screen
    auto* help = new ui::HelpButton(QStringLiteral("Topic"), QString(400, QLatin1Char('x')), &host);
    help->move(5, 5);
    ShowOffscreen(&host);

    QWidget* flyout = help->ShowFlyout();
    Settle();
    ASSERT_NE(flyout, nullptr);
    const QRect screen = help->screen()->availableGeometry();
    // (the shadow margin may hang over the edge, the surface doesn't)
    EXPECT_GE(flyout->geometry().left() + 14, screen.left());
    EXPECT_GE(flyout->geometry().top() + 14, screen.top());
    EXPECT_LE(flyout->geometry().right() - 14, screen.right());
    flyout->close();
    Settle();
}
