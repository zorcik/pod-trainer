<script>
import MenuButton from "../components/MenuButton.vue";
import NavbarComponent from "../components/NavbarComponent.vue";
import { useRouter } from "vue-router";
import { computed } from "vue";
import BLEService from "../services/BLEService.js";
import Loader from "../components/Loader.vue";

export default {
    data() {
        return {
            ScanResults: [],
            scanning: false,
            connected: false,
            connectedDeviceId: null,
        }
    },
    methods: {
        startScan()  {
            this.scanning = true;
            BLEService.scan().then(results => {
                this.ScanResults = results;
                console.log('Scan finished, devices found:', this.ScanResults);
                this.scanning = false;
            });

        },
        useDevice(device) {
            BLEService.useDevice(device).then(() => {
                console.log('Connected (2) to device:', device.deviceId);
                console.log('BLE device:', BLEService.deviceId);
                this.connectedDeviceId = BLEService.deviceId;
                this.connected = true;
            });
        },

        disconnect() {
            BLEService.disconnect();
            this.connected = false;
            this.connectedDeviceId = null;
        },
        sendData() {
            console.log('Sending data to device:', this.connectedDeviceId);
            // Implement data sending logic here
            BLEService.sendData("Hello from Vue.js!").then(() => {
                console.log('Data sent successfully');
            }).catch((error) => {
                console.error('Error sending data:', error);
            });
        },
    },
    mounted() {
        this.connected = BLEService.connected();
        if (this.connected) {
            this.connectedDeviceId = BLEService.deviceId;
        }
    },
    components: {
        MenuButton,
        NavbarComponent,
        Loader,
    },
}
</script>

<template>
    <NavbarComponent title="Settings Page">
      <template #left-button>
        <MenuButton />
      </template>
    </NavbarComponent>
    <div class="min-h-full p-0 flex flex-col gap-4">
        <div class="flex flex-col items-center justify-center">
        <h1 class="text-xl font-semibold mb-8">Settings Page</h1>
        <div class="flex flex-col items-center justify-center mb-8">
            <span class="loader" v-if="scanning"></span>
            <div v-if="connected">
                <div class="mb-4">
                    Connected to {{ connectedDeviceId }}.
                </div>
                <button class="btn btn-secondary" @click="disconnect()">Disconnect</button>
            </div>
            <div v-if="connected">
                <button class="btn btn-secondary" @click="sendData()">Send Data</button>
            </div>

            <div v-else>
                <div v-if="ScanResults.length === 0 && !scanning" class="mb-4">
                No BLE devices found yet.
                </div>
                <div v-if="ScanResults.length > 0" class="mb-4">
                <h2 class="text-lg font-semibold mb-2">Found BLE Devices:</h2>
                <ul class="list-disc list-inside">
                    <li v-for="device in ScanResults" class="mb-2">
                    <div><strong>ID:</strong> {{ device.device.deviceId || 'Unknown' }}</div>
                    <div><strong>Name:</strong> {{ device.localName}}</div>
                    <div><strong>UUID:</strong> {{ device.uuids }}</div>
                    <div><strong>RSSI:</strong> {{ device.rssi }}</div>
                    <div><button class="btn btn-primary" @click="useDevice(device.device)">Connect</button></div>
                    </li>
                </ul>
                </div>
                <button class="btn btn-primary" @click="startScan">Scan BLE Devices</button>
            </div>
        </div>

        </div>
  </div>
</template>

<style></style>
