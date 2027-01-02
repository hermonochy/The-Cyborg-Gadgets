#include "../hardware/WifiRadio.h"

namespace cyborg {

const char* textOf(WifiTrouble trouble) {
  switch (trouble) {
    case WifiTrouble::None: return "none";
    case WifiTrouble::NotFound: return "not in reach";
    case WifiTrouble::WrongPassword: return "probably a wrong password";
    case WifiTrouble::AuthenticationFailed: return "authentication failed";
    case WifiTrouble::AssociationTimeout: return "no answer from the access point";
    case WifiTrouble::NoAddress: return "no IP address (DHCP)";
    case WifiTrouble::LinkLost: return "connection lost";
    case WifiTrouble::AccessRefused: return "refused by the network";
    case WifiTrouble::NoInternet: return "no internet behind it";
    case WifiTrouble::DriverFailed: return "the radio failed";
  }
  return "";
}

}  // namespace cyborg
