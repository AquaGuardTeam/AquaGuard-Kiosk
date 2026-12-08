const clock = document.querySelector('#kiosk-clock');
const statusPanel = document.querySelector('.kiosk-status');
const conditionLabel = document.querySelector('#condition-label');
const connectionLabel = document.querySelector('#connection-label');
const modeButtons = [...document.querySelectorAll('[data-mode]')];
const presetButtons = [...document.querySelectorAll('[data-preset]')];
const modal = document.querySelector('#dispense-modal');
const dispenseTitle = document.querySelector('#dispense-title');
const dispenseStatus = document.querySelector('#dispense-status');
const countdown = document.querySelector('#dispense-countdown');
const stopButton = document.querySelector('#stop-dispensing');
const maintenanceScreen = document.querySelector('#maintenance-screen');
const readingElements = {
  ph: document.querySelector('[data-reading-value="ph"]'),
  tds: document.querySelector('[data-reading-value="tds"]'),
  turbidity: document.querySelector('[data-reading-value="turbidity"]'),
};

let dispenseTimer;
let remainingSeconds = 0;
let activeMode = 'cold';

function updateClock() {
  if (clock) clock.textContent = new Date().toLocaleTimeString([], { hour: '2-digit', minute: '2-digit' });
}

function formatReading(value, digits) {
  return typeof value === 'number' && Number.isFinite(value) ? value.toFixed(digits) : '—';
}

function updateStatus(data) {
  if (!['Normal', 'Warning', 'Critical', 'Unknown'].includes(data.condition)) return;
  statusPanel.className = `kiosk-status ${data.condition.toLowerCase()}`;
  conditionLabel.textContent = data.condition;
  readingElements.ph.textContent = formatReading(data.ph, 2);
  readingElements.tds.textContent = formatReading(data.tds_ppm, 0);
  readingElements.turbidity.textContent = formatReading(data.turbidity_ntu, 2);
  connectionLabel.textContent = data.maintenance_mode
    ? 'Under maintenance'
    : data.manual_valve_open ? 'Staff valve open · auto-closes in 10 seconds'
    : data.available ? 'Readings live' : 'Dispensing unavailable';
  presetButtons.forEach((button) => {
    button.disabled = !data.available || data.maintenance_mode || data.manual_valve_open
      || data.condition === 'Critical' || data.condition === 'Unknown';
  });
  if (maintenanceScreen) maintenanceScreen.hidden = !data.maintenance_mode;
  document.querySelector('#kiosk-session-count').textContent = String(data.session_count ?? 0);
  document.querySelector('#kiosk-volume').textContent = data.estimated_volume_liters === null
    || data.estimated_volume_liters === undefined
    ? 'Not calibrated'
    : `${Number(data.estimated_volume_liters).toFixed(2)} L`;
  document.querySelector('#kiosk-bottles').textContent = data.bottle_equivalents === null
    || data.bottle_equivalents === undefined
    ? 'Not calibrated'
    : Number(data.bottle_equivalents).toFixed(1);
  document.querySelector('#kiosk-last-service').textContent = data.last_filter_service
    ? new Date(data.last_filter_service).toLocaleDateString([], { day: '2-digit', month: 'short', year: 'numeric' })
    : 'Not recorded';
  if (data.dispensing && modal.hidden) {
    openDispenseModal('Water');
  } else if (!data.dispensing && !modal.hidden && !dispenseTimer) {
    modal.hidden = true;
  }
}

async function refreshStatus() {
  try {
    const response = await fetch('/api/status', { cache: 'no-store' });
    if (!response.ok) throw new Error(`Status request failed (${response.status})`);
    const data = await response.json();
    if (!data || typeof data !== 'object') throw new Error('Invalid status response');
    updateStatus(data);
  } catch (error) {
    statusPanel.className = 'kiosk-status unknown';
    conditionLabel.textContent = 'Unknown';
    connectionLabel.textContent = 'Connection interrupted';
    presetButtons.forEach((button) => { button.disabled = true; });
    console.warn('Kiosk status is unavailable.', error);
  }
}

function clearTimer() {
  if (dispenseTimer) window.clearInterval(dispenseTimer);
  dispenseTimer = undefined;
}

function openDispenseModal(label, durationSeconds) {
  dispenseTitle.textContent = label;
  dispenseStatus.textContent = 'Water flow is active.';
  remainingSeconds = durationSeconds;
  countdown.textContent = String(remainingSeconds);
  modal.hidden = false;
  clearTimer();
  dispenseTimer = window.setInterval(() => {
    remainingSeconds -= 1;
    countdown.textContent = String(Math.max(remainingSeconds, 0));
    if (remainingSeconds <= 0) void stopDispensing(false);
  }, 1000);
}

async function stopDispensing(stoppedByUser) {
  clearTimer();
  stopButton.disabled = true;
  try {
    const response = await fetch('/api/stop', { method: 'POST' });
    if (!response.ok) throw new Error(`Stop request failed (${response.status})`);
    dispenseStatus.textContent = stoppedByUser ? 'Dispensing stopped.' : 'Dispensing complete.';
    modal.hidden = true;
  } catch (error) {
    dispenseStatus.textContent = 'Could not confirm stop. Water flow will stop automatically.';
    console.error('The kiosk could not confirm that dispensing stopped.', error);
  } finally {
    stopButton.disabled = false;
    void refreshStatus();
  }
}

async function startDispensing(button) {
  button.disabled = true;
  const durationSeconds = Number(button.dataset.duration);
  try {
    const response = await fetch('/api/dispense', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ mode: activeMode, duration_seconds: durationSeconds }),
    });
    if (!response.ok) throw new Error(`Dispense request rejected (${response.status})`);
    presetButtons.forEach((item) => { item.classList.toggle('selected', item === button); });
    const temperature = activeMode === 'cold' ? 'Cold' : 'Room-temperature';
    openDispenseModal(`${button.dataset.preset} · ${temperature}`, durationSeconds);
  } catch (error) {
    window.alert('Dispensing is unavailable. Check fountain status and try again.');
    console.error('The kiosk could not send the dispensing request.', error);
  } finally {
    void refreshStatus();
  }
}

modeButtons.forEach((button) => button.addEventListener('click', () => {
  activeMode = button.dataset.mode;
  modeButtons.forEach((item) => item.setAttribute('aria-pressed', String(item === button)));
}));
presetButtons.forEach((button) => button.addEventListener('click', () => void startDispensing(button)));
stopButton.addEventListener('click', () => void stopDispensing(true));
updateClock();
window.setInterval(updateClock, 1000);
void refreshStatus();
window.setInterval(() => void refreshStatus(), 5000);