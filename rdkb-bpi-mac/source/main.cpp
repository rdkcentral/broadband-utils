/*
 * If not stated otherwise in this file or this component's LICENSE file the
 * following copyright and licenses apply:
 *
 * Copyright 2025 RDK Management
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
*/
// main.cpp
#include "interface.h"
#include "mac_generator.h"
#include "serial_utils.h"
#include <iostream>
#include <vector>

int main() {
    // Check if MAC addresses have already been assigned
    //if (checkIfMacAssigned()) {
      //  std::cout << "MAC addresses have already been assigned. Exiting." << std::endl;
        //return 0;
    //}
    
    // Define interfaces
    std::vector<Interface> interfaces = {
        {"lan0", 0x01, 0x00},
        {"lan1", 0x01, 0x01},
        {"lan2", 0x01, 0x02},
        {"lan3", 0x01, 0x03},
        {"wifi0", 0x02, 0x10},
        {"wifi1", 0x02, 0x20},
        {"wifi2", 0x02, 0x30},
#if defined(_EM_BUILD_)
        {"wifi0.1", 0x02, 0x11},
        {"wifi0.2", 0x02, 0x12},
        {"wifi1.1", 0x02, 0x21},
        {"wifi1.2", 0x02, 0x22},
        {"wifi1.3", 0x02, 0x23},
        {"wifi2.1", 0x02, 0x31},
        {"wifi2.2", 0x02, 0x32},
        {"wifi2.3", 0x02, 0x33},
#endif	
        {"brlan0", 0x03, 0x00},
#if defined(_EM_BUILD_) && defined(UWM_CTRL_WPS_SUPPORT)
        // Keep last: MAC's last byte uses the vector position, so existing entries must not shift
        {"wifi1.4", 0x02, 0x24}
#endif // _EM_BUILD_ && UWM_CTRL_WPS_SUPPORT
    };
    
    // Read serial number
    std::string serialNumber = readSerialNumber();
    if (serialNumber.empty()) {
        std::cerr << "Error: Could not read serial number" << std::endl;
        return 1;
    }
    
    std::cout << "Read serial number: " << serialNumber << std::endl;
    
    // Extract bytes from serial number
    std::vector<uint8_t> serialBytes = extractBytesFromSerial(serialNumber);
    if (serialBytes.size() < 3) {
        std::cerr << "Error: Not enough bytes in serial number" << std::endl;
        return 1;
    }
    
    // Generate MAC addresses for each interface
    std::vector<std::string> macAddresses;
       
    for (size_t i = 0; i < interfaces.size(); i++) {
         std::string macAddress = generateMacAddress(interfaces[i], serialBytes, static_cast<int>(i));
         std::cout << "Generated MAC address for " << interfaces[i].name << ": " << macAddress << std::endl;
        // Store MAC address for later writing to file
        macAddresses.push_back(macAddress);
    }
    
    // Write all MAC addresses to a single file
    writeAllMacAddresses(interfaces, macAddresses);
    
    // Mark as assigned
    markMacAssigned();
    std::cout << "MAC addresses written to file successfully" << std::endl;
    
    return 0;
}
