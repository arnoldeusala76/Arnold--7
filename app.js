import { initializeApp } from "https://www.gstatic.com/firebasejs/12.7.0/firebase-app.js";
import {
  getDatabase, ref, onValue, set
} from "https://www.gstatic.com/firebasejs/12.7.0/firebase-database.js";
import {
  getAuth, signInAnonymously
} from "https://www.gstatic.com/firebasejs/12.7.0/firebase-auth.js";

// ARNOLD FIREBASE PROJECT
const firebaseConfig = {
  apiKey: "AIzaSyB9-FYcrAgyAPitLZrJpxyMZs27TEtc9AQ",
  authDomain: "arnold-28517.firebaseapp.com",
  databaseURL: "https://arnold-28517-default-rtdb.europe-west1.firebasedatabase.app",
  projectId: "arnold-28517",
  storageBucket: "arnold-28517.firebasestorage.app",
  messagingSenderId: "443115176489",
  appId: "1:443115176489:web:844e596c22d9e63acb5238",
  measurementId: "G-LG8ZRN9EWD"
};

const app = initializeApp(firebaseConfig);
const db = getDatabase(app);
const auth = getAuth(app);

const $ = (id) => document.getElementById(id);
const sensorDataRef = ref(db, "ESP32_Data");
const led1CommandRef = ref(db, "LED_Control/LED1");
const led2CommandRef = ref(db, "LED_Control/LED2");
const led1StatusRef = ref(db, "LED_Status/LED1");
const led2StatusRef = ref(db, "LED_Status/LED2");
const motionRef = ref(db, "Motion_Status/detected");
const connectionRef = ref(db, ".info/connected");

let chart = null;
let allRecords = [];
let commandState = { LED1: false, LED2: false };
let actualLedState = { LED1: false, LED2: false };
let isAuthenticated = false;
let busy = { LED1: false, LED2: false };

function getPhilippineParts(date = new Date()) {
  const parts = new Intl.DateTimeFormat("en-CA", {
    timeZone: "Asia/Manila", year: "numeric", month: "2-digit", day: "2-digit"
  }).formatToParts(date);
  return Object.fromEntries(parts.map(p => [p.type, p.value]));
}

function getPhilippineDate() {
  const p = getPhilippineParts();
  return `${p.year}-${p.month}-${p.day}`;
}

function updateClock() {
  const now = new Date();
  $("liveClock").textContent = new Intl.DateTimeFormat("en-PH", {
    timeZone: "Asia/Manila", hour: "2-digit", minute: "2-digit",
    second: "2-digit", hour12: true
  }).format(now);
  $("liveDate").textContent = new Intl.DateTimeFormat("en-PH", {
    timeZone: "Asia/Manila", weekday: "long", year: "numeric",
    month: "long", day: "numeric"
  }).format(now);
}
updateClock();
setInterval(updateClock, 1000);
$("dateFilter").value = getPhilippineDate();

function setDot(elementId, online) {
  const el = $(elementId);
  if (!el) return;
  el.classList.toggle("online", !!online);
  el.classList.toggle("offline", !online);
}

function setConnection(connected) {
  $("connectionText").textContent = connected ? "DATABASE ONLINE" : "DATABASE OFFLINE";
  $("firebaseStatus").textContent = connected ? "CONNECTED" : "DISCONNECTED";
  setDot("connectionDot", connected);
  setDot("firebaseDot", connected);
}

function asBoolean(value) {
  return value === true || value === 1 || value === "1" || value === "true" || value === "ON";
}

function updateLedUI(which, state) {
  const number = which === "LED1" ? 1 : 2;
  const status = $(`led${number}Status`);
  const button = $(`led${number}Button`);
  status.textContent = state ? "ON" : "OFF";
  setDot(`led${number}Dot`, state);
  button.textContent = commandState[which] ? "TURN OFF" : "TURN ON";
  button.classList.toggle("is-on", commandState[which]);
  button.disabled = !isAuthenticated || busy[which];
}

function listenToLEDs() {
  onValue(led1StatusRef, (snapshot) => {
    actualLedState.LED1 = asBoolean(snapshot.val());
    updateLedUI("LED1", actualLedState.LED1);
  }, (error) => console.error("[FIREBASE] LED1 status:", error));

  onValue(led2StatusRef, (snapshot) => {
    actualLedState.LED2 = asBoolean(snapshot.val());
    updateLedUI("LED2", actualLedState.LED2);
  }, (error) => console.error("[FIREBASE] LED2 status:", error));

  onValue(led1CommandRef, (snapshot) => {
    commandState.LED1 = asBoolean(snapshot.val());
    updateLedUI("LED1", actualLedState.LED1);
  }, (error) => console.error("[FIREBASE] LED1 command:", error));

  onValue(led2CommandRef, (snapshot) => {
    commandState.LED2 = asBoolean(snapshot.val());
    updateLedUI("LED2", actualLedState.LED2);
  }, (error) => console.error("[FIREBASE] LED2 command:", error));
}

async function toggleLed(which) {
  if (!isAuthenticated || busy[which]) return;
  const nextState = !commandState[which];
  const targetRef = which === "LED1" ? led1CommandRef : led2CommandRef;
  busy[which] = true;
  updateLedUI(which, actualLedState[which]);
  try {
    await set(targetRef, nextState);
    commandState[which] = nextState;
    console.log(`[LED] ${which} command set to ${nextState ? "ON" : "OFF"}`);
  } catch (error) {
    console.error(`[FIREBASE] Unable to control ${which}:`, error);
    alert(`Unable to control ${which}. Check Firebase connection and database rules.`);
  } finally {
    busy[which] = false;
    updateLedUI(which, actualLedState[which]);
  }
}

$("led1Button").addEventListener("click", () => toggleLed("LED1"));
$("led2Button").addEventListener("click", () => toggleLed("LED2"));

function listenToMotion() {
  onValue(motionRef, (snapshot) => {
    const detected = asBoolean(snapshot.val());
    $("motionStatus").textContent = detected ? "MOTION DETECTED" : "NO MOTION";
    $("motionDescription").textContent = detected
      ? "Movement detected. ESP32 motion priority is active."
      : "Area is clear. Manual LED commands are available.";
    setDot("motionDot", detected);
  }, (error) => {
    console.error("[FIREBASE] Motion status:", error);
    $("motionStatus").textContent = "UNAVAILABLE";
  });
}

function parseRecords(data) {
  const records = [];
  if (!data || typeof data !== "object") return records;

  for (const [date, dayData] of Object.entries(data)) {
    if (!dayData || typeof dayData !== "object") continue;
    for (const [time, reading] of Object.entries(dayData)) {
      if (!reading || typeof reading !== "object") continue;
      const temperature = Number(reading.temperature);
      const humidity = Number(reading.humidity);
      if (!Number.isFinite(temperature) || !Number.isFinite(humidity)) continue;
      records.push({ date, time, temperature, humidity });
    }
  }
  records.sort((a, b) => `${a.date} ${a.time}`.localeCompare(`${b.date} ${b.time}`));
  return records;
}

function listenToSensorData() {
  onValue(sensorDataRef, (snapshot) => {
    allRecords = parseRecords(snapshot.val());
    $("recordCount").textContent = String(allRecords.length);

    if (allRecords.length) {
      const latest = allRecords[allRecords.length - 1];
      $("temperatureValue").textContent = latest.temperature.toFixed(1);
      $("humidityValue").textContent = latest.humidity.toFixed(1);
      $("temperatureStatus").textContent = "SENSOR DATA RECEIVED";
      $("humidityStatus").textContent = "SENSOR DATA RECEIVED";
      $("lastUpdate").textContent = `${latest.date} ${latest.time}`;
    } else {
      $("temperatureValue").textContent = "--.-";
      $("humidityValue").textContent = "--.-";
      $("temperatureStatus").textContent = "AWAITING SENSOR";
      $("humidityStatus").textContent = "AWAITING SENSOR";
      $("lastUpdate").textContent = "Waiting for data...";
    }
    renderSelectedDate();
  }, (error) => {
    console.error("[FIREBASE] Sensor data:", error);
    $("lastUpdate").textContent = "Unable to load data";
  });
}

function initializeChart() {
  const canvas = $("sensorChart");
  if (!canvas || typeof Chart === "undefined") {
    console.error("[CHART] Chart.js was not loaded.");
    return;
  }

  chart = new Chart(canvas, {
    type: "line",
    data: {
      labels: [],
      datasets: [
        {
          label: "Temperature (°C)", data: [], yAxisID: "y",
          borderColor: "#22d3ee", backgroundColor: "rgba(34,211,238,.10)",
          borderWidth: 2, pointRadius: 2, pointHoverRadius: 5, tension: 0.3, fill: false
        },
        {
          label: "Humidity (%)", data: [], yAxisID: "y1",
          borderColor: "#38bdf8", backgroundColor: "rgba(56,189,248,.10)",
          borderWidth: 2, pointRadius: 2, pointHoverRadius: 5, tension: 0.3, fill: false
        }
      ]
    },
    options: {
      responsive: true, maintainAspectRatio: false,
      interaction: { mode: "index", intersect: false },
      plugins: {
        legend: { display: false },
        tooltip: { backgroundColor: "#0c131d", titleColor: "#e2e8f0", bodyColor: "#cbd5e1", borderColor: "#2a3a4d", borderWidth: 1 }
      },
      scales: {
        x: { ticks: { color: "#64748b", maxTicksLimit: 10 }, grid: { color: "rgba(100,116,139,.12)" } },
        y: { position: "left", ticks: { color: "#22d3ee" }, grid: { color: "rgba(100,116,139,.12)" }, title: { display: true, text: "°C", color: "#22d3ee" } },
        y1: { position: "right", min: 0, max: 100, ticks: { color: "#38bdf8" }, grid: { drawOnChartArea: false }, title: { display: true, text: "%", color: "#38bdf8" } }
      }
    }
  });
}

function renderSelectedDate() {
  const selectedDate = $("dateFilter").value || getPhilippineDate();
  const filtered = allRecords.filter(record => record.date === selectedDate);
  if (chart) {
    chart.data.labels = filtered.map(record => record.time);
    chart.data.datasets[0].data = filtered.map(record => record.temperature);
    chart.data.datasets[1].data = filtered.map(record => record.humidity);
    chart.update();
  }

  const body = $("historyBody");
  if (!filtered.length) {
    body.innerHTML = `<tr><td colspan="6" class="empty-state">No sensor records found for ${selectedDate}.</td></tr>`;
    return;
  }

  const newestFirst = [...filtered].reverse();
  body.innerHTML = newestFirst.map((record, index) => `
    <tr>
      <td>${index + 1}</td>
      <td>${escapeHtml(record.date)}</td>
      <td>${escapeHtml(record.time)}</td>
      <td>${record.temperature.toFixed(1)} °C</td>
      <td>${record.humidity.toFixed(1)} %</td>
      <td><span class="normal-status">RECORDED</span></td>
    </tr>
  `).join("");
}

function escapeHtml(value) {
  return String(value).replace(/[&<>"']/g, char => ({
    "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;"
  })[char]);
}

$("dateFilter").addEventListener("change", renderSelectedDate);

function startRealtimeListeners() {
  onValue(connectionRef, (snapshot) => setConnection(snapshot.val() === true));
  listenToSensorData();
  listenToLEDs();
  listenToMotion();
}

initializeChart();

signInAnonymously(auth)
  .then(() => {
    isAuthenticated = true;
    console.log("[FIREBASE] Arnold anonymous authentication successful.");
    $("led1Button").disabled = false;
    $("led2Button").disabled = false;
    startRealtimeListeners();
  })
  .catch((error) => {
    console.error("[FIREBASE] Anonymous authentication failed:", error);
    $("firebaseStatus").textContent = "AUTHENTICATION FAILED";
    $("connectionText").textContent = "AUTH ERROR";
    alert("Firebase sign-in failed. Enable Anonymous Authentication and check the Realtime Database rules.");
  });

console.log("CORE // Arnold Activity 7 Dashboard Loaded.");
