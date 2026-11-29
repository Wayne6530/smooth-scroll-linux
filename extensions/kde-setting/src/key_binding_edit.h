// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#pragma once

#include <QPlainTextEdit>
#include <QString>
#include <QVariantList>

class QEvent;
class QFocusEvent;
class QKeyEvent;
class QResizeEvent;

namespace SmoothScrollSettings
{

// The settings page accepts at most this many keys per binding list. The limit
// is a UI policy only: the daemon keeps reading longer lists, so a
// configuration that already binds more keys stays visible and editable.
constexpr int MaxKeyboardKeys = 5;

QString keyboardKeyLabel(int code);
QString displayKeyArray(const QVariantList& values);
bool parseKeyArray(const QString& text, QVariantList* values);

// True when a list of `next` keys may replace a list of `current` keys. Only
// growth is limited: lists above MaxKeyboardKeys can still shrink, and a full
// list can still be saved unchanged.
bool keyboardKeyCountAllowed(int current, int next);

// Editor for a key list that wraps instead of clipping. It keeps the plain
// text "Left Shift (42), Right Shift (54)" format of the former QLineEdit, but
// grows in height so every bound key stays readable at narrow window widths.
class KeyBindingEdit : public QPlainTextEdit
{
  Q_OBJECT

public:
  explicit KeyBindingEdit(QWidget* parent = nullptr);

  QString keyText() const;
  void setKeyText(const QString& text);
  void setKeyValues(const QVariantList& values);

  QSize sizeHint() const override;
  QSize minimumSizeHint() const override;

Q_SIGNALS:
  // Mirrors QLineEdit::editingFinished: emitted on Return/Enter and when the
  // editor loses focus, so the page can rewrite the canonical key labels.
  void editingFinished();

protected:
  void keyPressEvent(QKeyEvent* event) override;
  void focusOutEvent(QFocusEvent* event) override;
  void resizeEvent(QResizeEvent* event) override;
  void changeEvent(QEvent* event) override;

private:
  void updateHeight();

  bool m_updatingHeight = false;
};

}  // namespace SmoothScrollSettings
