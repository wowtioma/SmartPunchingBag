#if __has_include("device_config.local.h")
#include "device_config.local.h"
#else
static constexpr char bag_ssid[]="", bag_password[]="", bag_url[]="", bag_key[]="", bag_token[]="";
#endif

extern const char* const wifiName = bag_ssid;
extern const char* const wifiPassword = bag_password;
extern const char* const projectUrl = bag_url;
extern const char* const publishableKey = bag_key;
extern const char* const deviceToken = bag_token;
