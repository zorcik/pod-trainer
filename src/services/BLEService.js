import { BleClient, numbersToDataView, numberToUUID } from '@capacitor-community/bluetooth-le';

class BLEService {

    deviceId = '';
    deviceUUID = '';

    connected() {
        return this.deviceId != '';
    };

    onDisconnect(Id) {
        console.log('Device disconnected', Id);
        // Optionally, navigate back to the home or scan page
        this.deviceId = '';
    };

    async disconnect() {
        try {
            console.log('Disconnecting from device', this.deviceId);
            await BleClient.disconnect(this.deviceId);
            console.log('Disconnected from device', this.deviceId);
            this.deviceId = '';
        } catch (error) {
            console.error('Error disconnecting from device', error);
        }
    }

    async useDevice(device) {
        try {
            await BleClient.initialize();
            console.log('Connecting to device', device.name);
            await BleClient.connect(device.deviceId, (deviceId) => onDisconnect(deviceId));
            console.log('Connected to device', device.name);
            this.deviceId = device.deviceId;
            return new Promise((resolve) => {
                resolve(device.deviceId);
            });

        } catch (error) {
            console.error('Error connecting to device', error);
        }
    };

    async scan() {
        let results = [];
        try {
            await BleClient.initialize();

            await BleClient.requestLEScan(
                {},
                (result) => {
                    console.log('received new scan result', result);
                    results.push(result);
                },
            );

            return new Promise((resolve) => {
                setTimeout(async () => {
                    await BleClient.stopLEScan();
                    console.log('stopped scanning');
                    resolve(results);
                }, 2000);
            });
        } catch (error) {
            console.error(error);
        }
        return results;
    }

    async sendData(data) {
        try {
            const serviceUUID = '6E400001-B5A3-F393-E0A9-E50E24DCCA9E';
            const characteristicUUID = '6E400002-B5A3-F393-E0A9-E50E24DCCA9E';

            await BleClient.write(this.deviceId, serviceUUID, characteristicUUID, numbersToDataView([1, 0]));

            console.log('Data sent successfully');
        } catch (error) {
            console.error('Error sending data', error);
        }
    }
}

export default new BLEService();