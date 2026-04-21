#include "WiFi.h"
#include <esp_now.h>

typedef struct {
  int container_id;
  float volume;
  int price;
} InvoiceRequest;

InvoiceRequest incoming;

void printInvoice(int container_id, int volume, int price) {
  Serial.printf("Container : %d\n", container_id);
  Serial.printf("Volume    : %f ml\n", volume);
  Serial.printf("Price     : %d BDT\n", price);
}

void onDataRecv(const esp_now_recv_info_t *info, const uint8_t *incomingData, int len) {
  // get sender esp's mac, this is optional but might come out as useful
  char macStr[18];
  snprintf(macStr, sizeof(macStr),
           "%02X:%02X:%02X:%02X:%02X:%02X",
           info->src_addr[0], info->src_addr[1], info->src_addr[2],
           info->src_addr[3], info->src_addr[4], info->src_addr[5]);

  Serial.print("Received from: ");
  Serial.println(macStr);

  memcpy(&incoming, incomingData, sizeof(incoming));

  Serial.printf("Container: %d | Volume: %f ml\n",
                incoming.container_id, incoming.volume);

  printInvoice(incoming.container_id, incoming.volume, incoming.price);
}


void setup(){
  Serial.begin(115200);

  // setting wifi to station mode - idk why
  WiFi.mode(WIFI_STA);

  // init wifi
  WiFi.begin();

  // get mac address
  Serial.print("[WiFi]    MAC Address: ");  // B0:CB:D8:CD:F2:C8
  Serial.println(WiFi.macAddress());

  // init esp_now
  if (esp_now_init() != ESP_OK) {
    Serial.println("[ESP_NOW] Init failed!");
    return;
  }
  Serial.println("[ESP_NOW] Init successful! :D");
  esp_now_register_recv_cb(onDataRecv);
}

void loop(){}
