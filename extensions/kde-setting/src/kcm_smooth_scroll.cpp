// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#include "config_page.h"
#include "service_page.h"

#include <KLocalizedString>
#include <KCModule>
#include <KPluginFactory>

#include <QTabWidget>
#include <QVBoxLayout>

namespace SmoothScrollSettings
{

class SmoothScrollKcm : public KCModule
{
  Q_OBJECT

public:
  SmoothScrollKcm(QObject* parent, const KPluginMetaData& data)
    : KCModule(parent, data)
  {
    QWidget* container = widget();
    auto* layout = new QVBoxLayout(container);
    layout->setContentsMargins(0, 0, 0, 0);

    m_tabs = new QTabWidget(container);
    m_tabs->setObjectName(QStringLiteral("smoothScrollTabs"));
    m_configPage = new ConfigPage(m_tabs);
    m_configPage->setObjectName(QStringLiteral("configPage"));
    m_servicePage = new ServicePage(m_tabs);
    m_servicePage->setObjectName(QStringLiteral("servicePage"));
    m_tabs->addTab(m_configPage, i18nd("smooth-scroll-settings", "Configuration"));
    m_tabs->addTab(m_servicePage, i18nd("smooth-scroll-settings", "Service"));
    layout->addWidget(m_tabs);

    connect(m_configPage, &ConfigPage::dirtyChanged, this, [this](bool dirty) {
      if (dirty)
        markAsChanged();
      else
        setNeedsSave(false);
    });
    connect(m_configPage, &ConfigPage::saved, this, [this] { setNeedsSave(false); });
  }

  void load() override
  {
    m_configPage->load();
    m_servicePage->refresh();
  }

  void save() override
  {
    if (m_configPage->save())
      setNeedsSave(false);
  }

  void defaults() override
  {
    m_configPage->defaults();
  }

private:
  QTabWidget* m_tabs = nullptr;
  ConfigPage* m_configPage = nullptr;
  ServicePage* m_servicePage = nullptr;
};

K_PLUGIN_CLASS_WITH_JSON(SmoothScrollKcm, "kcm_smooth_scroll.json")

}  // namespace SmoothScrollSettings

#include "kcm_smooth_scroll.moc"
