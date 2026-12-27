module;

#include <iosfwd>

export module mitool.app.service_io;

import mitool.services.install;

export namespace mitool::app {

services::ServiceCallbacks terminalCallbacks(std::ostream *log = nullptr);
void installWithLog(const services::InstallRequest &request);

} // namespace mitool::app
