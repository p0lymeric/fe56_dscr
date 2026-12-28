#include "widgets/connectionpill.h"
#include "ui_connectionpill.h"

ConnectionPill::ConnectionPill(QWidget *parent)
    : QPushButton(parent)
    , ui(new Ui::ConnectionPill)
{
    ui->setupUi(this);
}

ConnectionPill::~ConnectionPill() {
    delete ui;
}
