#include "core/config/Configuration.hpp"
#include "core/geometry/DetectorModel.hpp"
#include "core/messenger/Messenger.hpp"
#include "core/module/Module.hpp"
#include "tools/ROOT.h"
#include "objects/PixelCharge.hpp"
#include "objects/ReducedPixelCharge.hpp"

#include <memory>
#include <string>
#include <vector>

namespace allpix {

class ReducedPixelChargeWriterModule : public Module {
public:
    ReducedPixelChargeWriterModule(Configuration& config, Messenger* messenger, std::shared_ptr<Detector> detector);
    
	void initialize() override;
    void run(Event* event) override;
    void finalize() override;

private:
    Messenger* messenger_;
};

} // namespace allpix

