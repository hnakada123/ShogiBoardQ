/// @file paginationbar.cpp
/// @brief 再利用ページネーション部品の実装

#include "paginationbar.h"

#include <QHBoxLayout>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>

PaginationBar::PaginationBar(const Config& config, QWidget* parent)
    : QWidget(parent)
{
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(0, 0, 0, 0);

    m_first = new QPushButton(config.firstLabel, this);
    m_previous = new QPushButton(config.previousLabel, this);
    m_page = new QSpinBox(this);
    if (!config.pageSpinObjectName.isEmpty()) m_page->setObjectName(config.pageSpinObjectName);
    m_page->setRange(1, 1);
    m_next = new QPushButton(config.nextLabel, this);
    if (!config.nextButtonObjectName.isEmpty()) m_next->setObjectName(config.nextButtonObjectName);
    m_last = new QPushButton(config.lastLabel, this);

    row->addWidget(m_first);
    row->addWidget(m_previous);
    row->addWidget(m_page);
    row->addWidget(m_next);
    row->addWidget(m_last);

    connect(m_first, &QPushButton::clicked, this, &PaginationBar::onFirstClicked);
    connect(m_previous, &QPushButton::clicked, this, &PaginationBar::onPreviousClicked);
    connect(m_next, &QPushButton::clicked, this, &PaginationBar::onNextClicked);
    connect(m_last, &QPushButton::clicked, this, &PaginationBar::onLastClicked);
    connect(m_page, &QSpinBox::valueChanged, this, &PaginationBar::pageChanged);
    syncButtons();
}

int PaginationBar::currentPage() const
{
    return m_page->value();
}

void PaginationBar::setPage(int page)
{
    m_page->setValue(page);
}

void PaginationBar::setPageSilently(int page)
{
    const QSignalBlocker blocker(m_page);
    m_page->setValue(page);
    syncButtons();
}

void PaginationBar::updatePageState(int totalPages, bool hasItems)
{
    const int safePages = qMax(1, totalPages);
    {
        const QSignalBlocker blocker(m_page);
        m_page->setMaximum(safePages);
    }
    m_page->setEnabled(hasItems);
    syncButtons();
}

void PaginationBar::syncButtons()
{
    const int cur = m_page->value();
    const int maxPage = m_page->maximum();
    m_first->setEnabled(cur > 1);
    m_previous->setEnabled(cur > 1);
    m_next->setEnabled(cur < maxPage);
    m_last->setEnabled(cur < maxPage);
}

void PaginationBar::onFirstClicked() { m_page->setValue(1); }
void PaginationBar::onPreviousClicked() { m_page->setValue(m_page->value() - 1); }
void PaginationBar::onNextClicked() { m_page->setValue(m_page->value() + 1); }
void PaginationBar::onLastClicked() { m_page->setValue(m_page->maximum()); }
