#include "../Bench.h"

using namespace cyborg;

TEST(everyOperationKnowsWhoMayUseIt) {
  Bench bench;
  Gadget owner(bench, 1), gadget(bench, 2), stranger(bench, 3);
  EQUAL(owner.pair(), Status::Ok);
  bench.app->gadgets.openWindow(60);
  EQUAL(gadget.pair(), Status::Ok);
  bench.app->gadgets.closeWindow();
  EQUAL(stranger.connect(), Status::Ok);
  std::vector<ServiceSummary> services;
  EQUAL(owner.server.listServices(services), Status::Ok);
  int guarded = 0, open = 0;
  for (const ServiceSummary& service : services) {
    ServiceDetails details;
    EQUAL(owner.server.describeService(service.id, details), Status::Ok);
    for (const auto& operation : details.operations) {
      if (operation.access > link::Access::Visitor) {
        EQUAL(stranger.server.call(service.id, operation.id, nullptr), Status::NotPaired);
        ++guarded;
      } else {
        ++open;
        printf("  open to everybody: %s %s\n", details.name.c_str(), operation.name.c_str());
      }
      if (operation.access > link::Access::Gadget) EQUAL(gadget.server.call(service.id, operation.id, nullptr), Status::PermissionDenied);
    }
  }
  CHECK(guarded > 40 && open <= 6);
}
