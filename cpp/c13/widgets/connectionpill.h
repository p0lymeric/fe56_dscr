#pragma once

#include <QPushButton>

namespace Ui {
class ConnectionPill;
}

class ConnectionPill : public QPushButton {
    Q_OBJECT

public:
    explicit ConnectionPill(QWidget *parent = nullptr);
    ~ConnectionPill();

private:
    Ui::ConnectionPill *ui;
};
