#pragma once

namespace ecscope::graphics::opengl {

// Writes in the log of the engine what the driver has to say about the calls
// that it gets. Only the windows that ask for it have these messages.
void log_driver_messages();

}  // namespace ecscope::graphics::opengl
