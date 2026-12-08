const clock = document.querySelector('#kiosk-clock');
const statusPanel = document.querySelector('.kiosk-status');
const conditionLabel = document.querySelector('#condition-label');
const modeButtons = [...document.querySelectorAll('[data-mode]')];
const presetButtons = [...document.querySelectorAll('[data-preset]')];
const modal = document.querySelector('#dispense-modal');
const dispenseTitle = document.querySelector('#dispense-title');
const dispenseStatus = document.querySelector('#dispense-status');
const countdown = document.querySelector('#dispense-countdown');
const stopButton = document.querySelector('#stop-dispensing');
const maintenanceScreen = document.querySelector('#maintenance-screen');
const temperatureStatus = document.querySelector('#temperature-status');
const modalCancel = document.querySelector('#modal-cancel');
const temperatureBadge = document.querySelector('#temperature-badge');
const containerSelection = document.querySelector('#container-selection');
const activeDispensing = document.querySelector('#active-dispensing');
const readingElements = {
  ph: document.querySelector('[data-reading-value="ph"]'),
  tds: document.querySelector('[data-reading-value="tds"]'),
  turbidity: document.querySelector('[data-reading-value="turbidity"]'),
};

let dispenseTimer;
let inactivityTimer;
let modalCloseTimer;
let modalOpenFrame;
let remainingSeconds = 0;
let activeMode = null;
let previewMode = true;

// Cancel a pending close or animation frame before starting a new modal transition.
function cancelModalTransition() {
  if (modalCloseTimer) window.clearTimeout(modalCloseTimer);
  if (modalOpenFrame) window.cancelAnimationFrame(modalOpenFrame);
  modalCloseTimer = undefined;
  modalOpenFrame = undefined;
}

// Hide the modal after its fade-out finishes; the timer is a fallback if no event fires.
function finishModalClose() {
  if (modal.classList.contains('is-open')) return;
  if (modalCloseTimer) window.clearTimeout(modalCloseTimer);
  modalCloseTimer = undefined;
  modal.hidden = true;
  containerSelection.hidden = false;
  activeDispensing.hidden = true;
}

// Show the modal first, then add the open class on the next frame to trigger its transition.
function showModal() {
  cancelModalTransition();
  modal.hidden = false;
  modal.classList.remove('is-open');
  modalOpenFrame = window.requestAnimationFrame(() => {
    modalOpenFrame = undefined;
    if (!modal.hidden) modal.classList.add('is-open');
  });
}

// Keep the clock updated in the kiosk's local time format.
function updateClock() {
  if (clock) clock.textContent = new Date().toLocaleTimeString([], { hour: '2-digit', minute: '2-digit' });
}

// Format valid numeric readings and show a dash when a value is missing.
function formatReading(value, digits) {
  return typeof value === 'number' && Number.isFinite(value) ? value.toFixed(digits) : '—';
}

// Apply a status response to the labels, readings, availability, and maintenance overlay.
function updateStatus(data) {
  if (!['Normal', 'Warning', 'Critical', 'Unknown'].includes(data.condition)) return;
  statusPanel.className = `kiosk-status ${data.condition.toLowerCase()}`;
  conditionLabel.textContent = data.condition;
  if (readingElements.ph) readingElements.ph.textContent = formatReading(data.ph, 2);
  if (readingElements.tds) readingElements.tds.textContent = formatReading(data.tds_ppm, 0);
  if (readingElements.turbidity) readingElements.turbidity.textContent = formatReading(data.turbidity_ntu, 2);
  const previewReading = data.preview_reading;
  if (previewReading) {
    if (readingElements.ph) readingElements.ph.textContent = '7.21';
    if (readingElements.tds) readingElements.tds.textContent = '43';
    if (readingElements.turbidity) readingElements.turbidity.textContent = '1.55';
  }
  const dispensingDisabled = !data.available || data.maintenance_mode || data.manual_valve_open
    || data.condition === 'Critical' || data.condition === 'Unknown';
  modeButtons.forEach((button) => { button.disabled = dispensingDisabled; });
  presetButtons.forEach((button) => { button.disabled = dispensingDisabled; });
  if (temperatureStatus) {
    temperatureStatus.textContent = data.maintenance_mode
      ? 'Dispensing is unavailable while the kiosk is under maintenance.'
      : data.condition === 'Critical'
        ? 'Dispensing is unavailable while the fountain condition is Critical.'
        : '';
  }
  if (maintenanceScreen) maintenanceScreen.hidden = !data.maintenance_mode;
  const sessionCount = document.querySelector('#kiosk-session-count');
  if (sessionCount) sessionCount.textContent = String(data.session_count ?? 0);
  const volume = document.querySelector('#kiosk-volume');
  if (volume) volume.textContent = data.estimated_volume_liters === null
    || data.estimated_volume_liters === undefined
    ? 'Not calibrated'
    : `${Number(data.estimated_volume_liters).toFixed(2)} L`;
  const bottles = document.querySelector('#kiosk-bottles');
  if (bottles) bottles.textContent = data.bottle_equivalents === null
    || data.bottle_equivalents === undefined
    ? 'Not calibrated'
    : Number(data.bottle_equivalents).toFixed(1);
  const lastService = document.querySelector('#kiosk-last-service');
  if (lastService) lastService.textContent = data.last_filter_service
    ? new Date(data.last_filter_service).toLocaleDateString([], { day: '2-digit', month: 'short', year: 'numeric' })
    : 'Not recorded';
  if (!data.dispensing && activeMode && !modal.hidden && activeDispensing && !activeDispensing.hidden) {
    closeModal(false);
  }
}

// Load the latest backend status; use sample readings when opened without the kiosk API.
async function refreshStatus() {
  try {
    const response = await fetch('./../api/status', { cache: 'no-store' });
    if (!response.ok) throw new Error(`Status request failed (${response.status})`);
    const data = await response.json();
    if (!data || typeof data !== 'object') throw new Error('Invalid status response');
    previewMode = false;
    updateStatus(data);
  } catch (error) {
    previewMode = true;
    statusPanel.className = 'kiosk-status normal';
    conditionLabel.textContent = 'Normal';
    if (readingElements.ph) readingElements.ph.textContent = '7.21';
    if (readingElements.tds) readingElements.tds.textContent = '43';
    if (readingElements.turbidity) readingElements.turbidity.textContent = '1.55';
    modeButtons.forEach((button) => { button.disabled = false; });
    presetButtons.forEach((button) => { button.disabled = false; });
    if (temperatureStatus) temperatureStatus.textContent = '';
    console.info('AquaGuard kiosk preview mode.', error);
  }
}

// Stop the active serving countdown.
function clearTimer() {
  if (dispenseTimer) window.clearInterval(dispenseTimer);
  dispenseTimer = undefined;
}

// Clear the selection modal's inactivity timeout.
function clearInactivityTimer() {
  if (inactivityTimer) window.clearTimeout(inactivityTimer);
  inactivityTimer = undefined;
}

// Close the container chooser if the user leaves it idle for 15 seconds.
function resetInactivityTimer() {
  clearInactivityTimer();
  inactivityTimer = window.setTimeout(() => closeModal(true), 15000);
}

// Set the selected temperature and open the container chooser.
function openContainerModal(mode) {
  activeMode = mode;
  temperatureBadge.textContent = mode === 'cold' ? 'Cold' : 'Room Temperature';
  containerSelection.hidden = false;
  activeDispensing.hidden = true;
  showModal();
  resetInactivityTimer();
}

// Stop dispensing if needed, then animate the modal closed and clear the selection.
function closeModal(clearSelection) {
  clearTimer();
  clearInactivityTimer();
  cancelModalTransition();
  modal.classList.remove('is-open');
  modalCloseTimer = window.setTimeout(() => {
    finishModalClose();
  }, 400);
  if (clearSelection) {
    activeMode = null;
    modeButtons.forEach((button) => button.setAttribute('aria-pressed', 'false'));
  }
}

// Finish hiding only after the modal backdrop's fade-out has completed.
modal.addEventListener('transitionend', (event) => {
  if (event.target === modal && event.propertyName === 'opacity') finishModalClose();
});

// Switch the modal to its progress ring and update the remaining time each second.
function openActiveDispensing(containerName, durationSeconds) {
  clearInactivityTimer();
  containerSelection.hidden = true;
  activeDispensing.hidden = false;
  const temperatureName = activeMode === 'cold' ? 'Cold' : 'Room Temperature';
  dispenseTitle.textContent = `Dispensing ${temperatureName} · ${containerName}`;
  dispenseStatus.textContent = 'Water flow is active.';
  remainingSeconds = durationSeconds;
  countdown.textContent = `${String(remainingSeconds).padStart(2, '0')}s`;
  const ringProgress = document.querySelector('#ring-progress');
  if (ringProgress) {
    const ringRadius = 72;
    const ringCircumference = 2 * Math.PI * ringRadius;
    ringProgress.style.strokeDasharray = `${ringCircumference}`;
    ringProgress.style.strokeDashoffset = '0';
  }
  clearTimer();
  dispenseTimer = window.setInterval(() => {
    remainingSeconds -= 1;
    countdown.textContent = `${String(Math.max(remainingSeconds, 0)).padStart(2, '0')}s`;
    const ringProgress = document.querySelector('#ring-progress');
    if (ringProgress) {
      const ringRadius = 72;
      const ringCircumference = 2 * Math.PI * ringRadius;
      const progress = Math.max(remainingSeconds / durationSeconds, 0);
      ringProgress.style.strokeDasharray = `${ringCircumference}`;
      ringProgress.style.strokeDashoffset = `${ringCircumference * (1 - progress)}`;
    }
    if (remainingSeconds <= 0) {
      clearTimer();
      dispenseStatus.textContent = 'Dispensing complete.';
      window.setTimeout(() => closeModal(true), 450);
    }
  }, 1000);
}

// Request a stop from the device, or finish locally when running in preview mode.
async function stopDispensing(stoppedByUser) {
  clearTimer();
  clearInactivityTimer();
  stopButton.disabled = true;
  if (previewMode) {
    dispenseStatus.textContent = stoppedByUser ? 'Dispensing stopped.' : 'Dispensing complete.';
    closeModal(true);
    stopButton.disabled = false;
    return;
  }
  try {
    const response = await fetch('/api/control/dispensing/stop', { method: 'POST' });
    if (!response.ok) throw new Error(`Stop request failed (${response.status})`);
    dispenseStatus.textContent = stoppedByUser ? 'Dispensing stopped.' : 'Dispensing complete.';
    closeModal(true);
  } catch (error) {
    dispenseStatus.textContent = 'Could not confirm stop. Water flow will stop automatically.';
    console.error('The kiosk could not confirm that dispensing stopped.', error);
  } finally {
    stopButton.disabled = false;
    void refreshStatus();
  }
}

// Start the selected preset and open the active progress view when accepted.
async function startDispensing(button) {
  button.disabled = true;
  const durationSeconds = Number(button.dataset.duration);
  clearInactivityTimer();
  if (previewMode) {
    openActiveDispensing(button.dataset.preset, durationSeconds);
    button.disabled = false;
    return;
  }
  try {
    const response = await fetch('/api/control/dispensing', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ mode: activeMode, duration_seconds: durationSeconds }),
    });
    if (!response.ok) throw new Error(`Dispense request rejected (${response.status})`);
    openActiveDispensing(button.dataset.preset, durationSeconds);
  } catch (error) {
    window.alert('Dispensing is unavailable. Check fountain status and try again.');
    console.error('The kiosk could not send the dispensing request.', error);
  } finally {
    void refreshStatus();
  }
}

// Wire temperature selection, container presets, and modal controls.
modeButtons.forEach((button) => button.addEventListener('click', () => {
  if (button.disabled) return;
  modeButtons.forEach((item) => item.setAttribute('aria-pressed', String(item === button)));
  openContainerModal(button.dataset.mode);
}));
presetButtons.forEach((button) => button.addEventListener('click', () => void startDispensing(button)));
stopButton.addEventListener('click', () => void stopDispensing(true));
modalCancel.addEventListener('click', () => {
  if (!activeDispensing.hidden) void stopDispensing(true);
  else closeModal(true);
});
// Keep the clock and device readings current while the kiosk page is open.
updateClock();
window.setInterval(updateClock, 1000);
void refreshStatus();
window.setInterval(() => void refreshStatus(), 5000);