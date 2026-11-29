#pragma once

#include <QColor>
#include <QVariantAnimation>
#include <QWidget>

class QAbstractButton;
class QHBoxLayout;
class QLineEdit;
class QSpinBox;
class QTextEdit;
class QToolButton;

namespace wetype {

class InputField final : public QWidget {
public:
  enum class Kind { Text, Multiline, Search, Password, Integer };
  enum class Theme { System, Light, Dark };

  explicit InputField(Kind kind = Kind::Text, QWidget *parent = nullptr);

  QLineEdit *lineEdit() const;
  QTextEdit *textEdit() const;
  QSpinBox *spinBox() const;
  void addAction(QAbstractButton *button, bool fadeWhenDisabled = true);
  void enableClearButton();
  void setError(bool error);
  void setTheme(Theme theme, const QColor &accent = {});

protected:
  void changeEvent(QEvent *event) override;
  bool event(QEvent *event) override;
  bool eventFilter(QObject *watched, QEvent *event) override;
  void paintEvent(QPaintEvent *event) override;

private:
  void updateTheme();
  void updateSurface();
  void updateHeight();
  void updateClearButton();
  void animate(QVariantAnimation &animation, const QVariant &target);

  QHBoxLayout *layout_;
  QWidget *editor_ = nullptr;
  QToolButton *clear_ = nullptr;
  Theme theme_ = Theme::System;
  QColor accent_;
  QColor base_;
  QColor foreground_;
  QColor focus_;
  bool error_ = false;
  QVariantAnimation fill_;
  QVariantAnimation outline_;
  QVariantAnimation height_;
  QVariantAnimation clearVisibility_;
};

} // namespace wetype
