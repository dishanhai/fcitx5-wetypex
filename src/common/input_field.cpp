#include "input_field.hpp"

#include <QAbstractButton>
#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QEvent>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QIcon>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QtMath>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStyle>
#include <QTextDocument>
#include <QTextEdit>
#include <QToolButton>

#include <algorithm>

namespace wetype {
namespace {

constexpr int radius = 10;
constexpr int horizontalPadding = 10;
constexpr int verticalPadding = 6;
constexpr int iconSize = 16;
constexpr int actionSize = 26;

QColor mix(const QColor &base, const QColor &top, qreal amount) {
  return QColor::fromRgbF(base.redF() + (top.redF() - base.redF()) * amount,
                          base.greenF() + (top.greenF() - base.greenF()) * amount,
                          base.blueF() + (top.blueF() - base.blueF()) * amount);
}

QIcon fieldIcon(const char *name) {
  return QIcon(QStringLiteral(":/wetypex/input/") + QString::fromLatin1(name));
}

} // namespace

InputField::InputField(Kind kind, QWidget *parent)
    : QWidget(parent), layout_(new QHBoxLayout(this)) {
  setAttribute(Qt::WA_Hover);
  setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  layout_->setContentsMargins(horizontalPadding, verticalPadding,
                              horizontalPadding, verticalPadding);
  layout_->setSpacing(6);

  if (kind == Kind::Multiline) {
    auto *edit = new QTextEdit;
    edit->setAcceptRichText(false);
    edit->setTabChangesFocus(true);
    edit->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    edit->document()->setDocumentMargin(0);
    edit->setMinimumSize(0, 0);
    editor_ = edit;
    connect(edit->document()->documentLayout(),
            &QAbstractTextDocumentLayout::documentSizeChanged, this,
            [this] { updateHeight(); });
  } else if (kind == Kind::Integer) {
    editor_ = new QSpinBox;
  } else {
    editor_ = new QLineEdit;
  }
  layout_->addWidget(editor_, 1);
  setFocusPolicy(Qt::StrongFocus);
  setFocusProxy(editor_);

  if (kind == Kind::Search) {
    auto *icon = new QToolButton;
    icon->setFixedSize(iconSize, iconSize);
    icon->setIcon(fieldIcon("search.svg"));
    icon->setIconSize(QSize(iconSize, iconSize));
    icon->setFocusPolicy(Qt::NoFocus);
    icon->setAttribute(Qt::WA_TransparentForMouseEvents);
    icon->setStyleSheet(QStringLiteral("border:0; background:transparent; padding:0"));
    layout_->insertWidget(0, icon);
    enableClearButton();
  } else if (kind == Kind::Password) {
    lineEdit()->setEchoMode(QLineEdit::Password);
  }

  for (auto *animation : {&fill_, &outline_, &height_, &clearVisibility_})
    animation->setEasingCurve(QEasingCurve::InOutCubic);
  connect(&fill_, &QVariantAnimation::valueChanged, this, [this] { update(); });
  connect(&outline_, &QVariantAnimation::valueChanged, this, [this] { update(); });
  connect(&height_, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
    setFixedHeight(value.toInt());
  });
  connect(qApp, &QApplication::focusChanged, this, [this](QWidget *old, QWidget *now) {
    if (old == editor_ || now == editor_ || isAncestorOf(old) || isAncestorOf(now))
      updateSurface();
  });

  updateTheme();
  if (kind == Kind::Multiline)
    updateHeight();
  else
    setMinimumHeight(38);
}

QLineEdit *InputField::lineEdit() const { return qobject_cast<QLineEdit *>(editor_); }
QTextEdit *InputField::textEdit() const { return qobject_cast<QTextEdit *>(editor_); }
QSpinBox *InputField::spinBox() const { return qobject_cast<QSpinBox *>(editor_); }

void InputField::addAction(QAbstractButton *button, bool fadeWhenDisabled) {
  button->setIconSize(QSize(iconSize, iconSize));
  button->setFixedSize(actionSize, actionSize);
  button->setCursor(Qt::PointingHandCursor);
  button->setStyleSheet(QStringLiteral(
      "QAbstractButton { border:0; border-radius:7px; padding:0; background:transparent; }"
      "QAbstractButton:hover, QAbstractButton:focus { background:rgba(128,128,128,32); }"
      "QAbstractButton:pressed, QAbstractButton:checked { background:rgba(128,128,128,52); }"));
  layout_->addWidget(button);
  if (!fadeWhenDisabled)
    return;
  auto *effect = new QGraphicsOpacityEffect(button);
  const qreal initial = button->isEnabled() ? 1.0 : 0.45;
  effect->setOpacity(initial);
  button->setGraphicsEffect(effect);
  auto *animation = new QVariantAnimation(effect);
  animation->setEasingCurve(QEasingCurve::InOutCubic);
  animation->setStartValue(initial);
  animation->setEndValue(initial);
  connect(animation, &QVariantAnimation::valueChanged, button,
          [effect, button](const QVariant &value) {
            effect->setOpacity(value.toReal());
            const int size = qRound(iconSize * (0.85 + 0.15 * value.toReal()));
            if (button->iconSize().width() != size)
              button->setIconSize(QSize(size, size));
          });
  button->installEventFilter(this);
}

void InputField::enableClearButton() {
  if (clear_ || !lineEdit())
    return;

  clear_ = new QToolButton;
  clear_->setAccessibleName(tr("清除文本"));
  clear_->setIcon(fieldIcon("clear.svg"));
  addAction(clear_, false);
  auto *opacity = new QGraphicsOpacityEffect(clear_);
  clear_->setGraphicsEffect(opacity);
  clearVisibility_.setStartValue(0.0);
  clearVisibility_.setEndValue(0.0);
  opacity->setOpacity(0);
  clear_->setFocusPolicy(Qt::NoFocus);
  connect(&clearVisibility_, &QVariantAnimation::valueChanged, clear_,
          [this, opacity](const QVariant &value) {
            const auto progress = value.toReal();
            opacity->setOpacity(progress);
            const int size = qRound(iconSize * (0.8 + 0.2 * progress));
            if (clear_->iconSize().width() != size)
              clear_->setIconSize(QSize(size, size));
          });
  auto *edit = lineEdit();
  connect(edit, &QLineEdit::textChanged, this, [this] { updateClearButton(); });
  connect(clear_, &QToolButton::clicked, edit, [edit] {
    if (edit->isReadOnly())
      return;
    // Use an editing command so the clear can be undone.
    edit->setFocus(Qt::OtherFocusReason);
    edit->selectAll();
    edit->del();
  });
  updateClearButton();
}

void InputField::updateClearButton() {
  if (!clear_)
    return;
  const bool visible = !lineEdit()->text().isEmpty();
  if (!visible && clear_->hasFocus())
    lineEdit()->setFocus(Qt::OtherFocusReason);
  clear_->setEnabled(visible);
  clear_->setFocusPolicy(visible ? Qt::StrongFocus : Qt::NoFocus);
  clear_->setAttribute(Qt::WA_TransparentForMouseEvents, !visible);
  animate(clearVisibility_, visible ? 1.0 : 0.0);
}

void InputField::setError(bool error) {
  if (error_ == error)
    return;
  error_ = error;
  updateSurface();
}

void InputField::setTheme(Theme theme, const QColor &accent) {
  if (theme_ == theme && accent_ == accent)
    return;
  theme_ = theme;
  accent_ = accent;
  updateTheme();
}

void InputField::updateTheme() {
  const auto palette = QApplication::palette();
  const bool dark = theme_ == Theme::Dark ||
                    (theme_ == Theme::System && palette.color(QPalette::Window).lightness() < 128);
  base_ = QColor(dark ? "#2b2d2f" : "#eef0f1");
  foreground_ = QColor(dark ? "#e9ebed" : "#24282c");
  focus_ = accent_.isValid() ? accent_ : palette.color(QPalette::Active, QPalette::Highlight);
  const auto disabled = mix(foreground_, base_, 0.56);
  const QColor selectionText(focus_.lightness() < 130 ? "#ffffff" : "#111111");
  QPalette editorPalette = editor_->palette();
  editorPalette.setColor(QPalette::PlaceholderText, mix(foreground_, base_, 0.43));
  editor_->setPalette(editorPalette);
  editor_->setStyleSheet(QStringLiteral(
      "QLineEdit, QTextEdit, QSpinBox { border:0; padding:0; background:transparent;"
      "color:%1; selection-background-color:%2; selection-color:%3; }"
      "QLineEdit:disabled, QTextEdit:disabled, QSpinBox:disabled { color:%4; }")
      .arg(foreground_.name(), focus_.name(), selectionText.name(), disabled.name()));
  updateSurface();
}

void InputField::changeEvent(QEvent *event) {
  QWidget::changeEvent(event);
  switch (event->type()) {
  case QEvent::PaletteChange:
    updateTheme();
    break;
  case QEvent::EnabledChange:
    updateSurface();
    break;
  case QEvent::FontChange:
  case QEvent::StyleChange:
    if (textEdit())
      updateHeight();
    break;
  default:
    break;
  }
}

bool InputField::event(QEvent *event) {
  const bool result = QWidget::event(event);
  switch (event->type()) {
  case QEvent::ApplicationPaletteChange:
    updateTheme();
    break;
  case QEvent::HoverEnter:
  case QEvent::HoverLeave:
  case QEvent::Show:
  case QEvent::WindowActivate:
  case QEvent::WindowDeactivate:
    updateSurface();
    break;
  default:
    break;
  }
  return result;
}

bool InputField::eventFilter(QObject *watched, QEvent *event) {
  if (event->type() == QEvent::EnabledChange) {
    auto *button = static_cast<QAbstractButton *>(watched);
    if (auto *effect = button->graphicsEffect())
      if (auto *animation = effect->findChild<QVariantAnimation *>())
        animate(*animation, button->isEnabled() ? 1.0 : 0.45);
  }
  return QWidget::eventFilter(watched, event);
}

void InputField::animate(QVariantAnimation &animation, const QVariant &target) {
  if (animation.endValue() == target)
    return;
  const QVariant start = animation.currentValue();
  animation.stop();
  const int duration = std::clamp(style()->styleHint(QStyle::SH_Widget_Animation_Duration),
                                  0, 180);
  if (isVisible() && start.isValid() && duration > 0) {
    // Updating a running animation's keyframes must not publish its new end
    // value at the old playhead position.
    const QSignalBlocker block(&animation);
    animation.setDuration(duration);
    animation.setKeyValues({{0.0, start}, {1.0, target}});
    animation.setCurrentTime(0);
  } else {
    animation.setDuration(0);
    animation.setKeyValues({{0.0, target}, {1.0, target}});
  }
  animation.start();
}

void InputField::updateSurface() {
  const auto *focused = QApplication::focusWidget();
  const bool active = isEnabled() && isActiveWindow() &&
                      (hasFocus() || isAncestorOf(focused));
  QColor fill = base_;
  QColor outline = base_;
  outline.setAlpha(0);
  if (!isEnabled()) {
    fill = mix(base_, foreground_, 0.04);
  } else {
    if (underMouse() && !active)
      fill = mix(base_, foreground_, 0.045);
    if (error_ || active) {
      const QColor accent = error_ ? QColor("#ce5357") : focus_;
      fill = mix(base_, accent, 0.068);
      outline = accent;
      outline.setAlphaF(error_ ? 0.72 : 0.58);
    }
  }
  animate(fill_, fill);
  animate(outline_, outline);
}

void InputField::updateHeight() {
  const auto *edit = textEdit();
  const auto lineHeight = edit->fontMetrics().lineSpacing();
  const int padding = 2 * verticalPadding;
  const int contentHeight = qCeil(edit->document()->size().height());
  animate(height_, std::clamp(contentHeight + padding,
                              std::max(38, 2 * lineHeight + padding),
                              std::max(38, 5 * lineHeight + padding)));
}

void InputField::paintEvent(QPaintEvent *) {
  QPainter painter(this);
  painter.setRenderHint(QPainter::Antialiasing);
  const auto bounds = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
  QPainterPath surface;
  surface.addRoundedRect(bounds, radius, radius);
  painter.fillPath(surface, fill_.currentValue().value<QColor>());
  const auto outline = outline_.currentValue().value<QColor>();
  if (outline.alpha() > 0)
    painter.strokePath(surface, QPen(outline, 1));
}

} // namespace wetype
