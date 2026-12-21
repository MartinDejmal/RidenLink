#pragma once
#define SNTP_MAX_SERVERS 3
void sntp_stop();
void sntp_servermode_dhcp(int enabled);
void sntp_setserver(unsigned index, const void* address);
void sntp_setservername(unsigned index, const char* server);
void sntp_init();
