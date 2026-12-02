#pragma once
#include "../common/contract.h"
#include <functional>
class QWidget;
void openAdvancedCatalog(QWidget *parent, const lib::OperatorContext &op,
                         const std::function<void(qint64)> &details);
