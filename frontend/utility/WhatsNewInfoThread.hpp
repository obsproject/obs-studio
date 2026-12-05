#pragma once

#include <QThread>

#include <string>

class WhatsNewInfoThread : public QThread {
	Q_OBJECT

	virtual void run() override;

signals:
	void Result(const std::string &text);

public:
	inline WhatsNewInfoThread() {}
};
