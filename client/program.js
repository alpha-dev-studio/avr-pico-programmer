const SerialPort = require('serialport');
const fs = require("fs");

// Usage: node program.js [firmware.bin] [start address in hex] [serial port]
//   node program.js                     -> flash ./fw.bin at address 0 on COM3
//   node program.js fw.bin 7800         -> flash fw.bin at flash address 0x7800 (e.g. a bootloader linked for the 2KB boot section)
//   node program.js fw.bin 0 COM5       -> use another serial port
// The start address is a byte address in the ATmega328P flash and must be a multiple of the 128 byte page size.
const firmwarePath = process.argv[2] || "./fw.bin";
const startAddress = parseInt((process.argv[3] || "0").replace(/^0x/i, ""), 16);
const portPath = process.argv[4] || "COM3";

if (Number.isNaN(startAddress)) {
    console.log("Invalid start address, expected a hex byte address such as 0 or 7800!");
    process.exit(1);
}

const port = new SerialPort.SerialPort({
    baudRate: 115200,
    path: portPath,
    autoOpen: false
}, false);

const waitForData = () => {
    return new Promise((resolve, reject) => {
        const handler = data => {
            clearTimeout(timeout);
            resolve(data.toString("utf-8"));
        };

        let timeout = setTimeout(() => {
            port.removeListener("data", handler);
            reject("Response timeout!");
        }, 5000);

        port.once("data", handler);
    });
};

const data = fs.readFileSync(firmwarePath, { encoding: "hex" }).match(/.{1,2}/g).map(h => "0x" + h);

// Ensure the byte count is an even number (multiple of 2) for AVR flash word alignment (0xff = erased flash).
if (data.length % 2 !== 0) {
    data.push("0xff");
}

// The optional first token tells the programmer at which flash address the firmware has to be written.
const tokens = startAddress !== 0 ? ["s" + startAddress.toString(16)].concat(data) : data;

port.open((async (err) => {
    if (err) throw err;

    console.log("Serial connection port open!");

    port.write("?");
    if ((await waitForData()) !== "READY") {
        console.log("Programmer did not reply with ready signal!");
    }

    console.log("Sending over program bytes in hex.. (" + data.length + " bytes for flash address 0x" + startAddress.toString(16) + ")");

    for (const c of tokens) {
        port.write(c + " ");
        if ((await waitForData().catch(() => null)) !== c) {
            console.log("Programmer did not readback byte correctly!");
            process.exit();
        }
    }

    console.log("All program bytes sent over!\n");

    port.on("data", d => {
        const text = d.toString("utf-8");
        if (d.toString("hex") === "0d0a") return;

        if (text.includes("FINISH") || text.includes("FAILED")) {
            const message = text.replace("FINISH", "").replace("FAILED", "").trim();
            if (message) console.log("Message from programmer:", message);

            if (text.includes("FINISH")) {
                console.log("\nProgrammer has notified me that flashing is done - goodbye!");
                process.exit();
            }

            console.log("\nProgrammer has notified me that flashing FAILED - see the messages above, goodbye!");
            process.exit(1);
        }

        console.log("Message from programmer:", text);
    });

    // Send finish byte.
    port.write(new Uint8Array([13]));
}));
