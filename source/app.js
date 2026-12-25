'use strict';

function parseCredentials(raw) {
 const text=raw.trim();const valid=v=>typeof v==='string'&&/^[^\s@]+@[^\s@]+\.[^\s@]+$/.test(v);
 if(text.startsWith('{')){let v;try{v=JSON.parse(text);}catch{throw Error('Некорректный JSON');}const email=v.email||v.login,password=v.password||v.pass,secret=v.secret||v.totp||v['2fa']||'';if(!valid(email)||typeof password!=='string'||!password||typeof secret!=='string')throw Error('Нужны email, password и необязательный secret');return {email,password,secret};}
 const results=[];
 for(const delimiter of [/\r?\n/,/\t/,/\s*\|+\s*/,/\s*;+\s*/,/\s*:+\s*/,/\s*,+\s*/,/\s*-{2,}\s*/,/\s*={2,}\s*/,/\s+—\s+/,/\s+-\s+/,/\s+/]){
  const parts=text.split(delimiter).map(v=>v.trim());if(![2,3].includes(parts.length)||parts.some(v=>!v))continue;
  const emails=parts.map((v,i)=>valid(v)?i:-1).filter(i=>i>=0);if(emails.length!==1)continue;
  const email=parts.splice(emails[0],1)[0];
  if(parts.length===1){results.push({email,password:parts[0],secret:''});continue;}
  const secrets=parts.map((v,i)=>/^[A-Z2-7]{16,}={0,6}$/i.test(v.replace(/\s/g,''))?i:-1).filter(i=>i>=0);if(secrets.length!==1)continue;
  const secret=parts.splice(secrets[0],1)[0];results.push({email,password:parts[0],secret});
 }
 const unique=[...new Map(results.map(v=>[JSON.stringify(v),v])).values()];
 if(unique.length!==1)throw Error('Неоднозначные поля. Используйте JSON с email, password, secret.');return unique[0];
}

const $ = selector => document.querySelector(selector);
const icon = name => `<i class="i" data-icon="${name}" aria-hidden="true"></i>`;
const escapeHtml = value => String(value ?? '').replace(/[&<>"']/g, character => ({
  '&':'&amp;', '<':'&lt;', '>':'&gt;', '"':'&quot;', "'":'&#39;'
}[character]));
const readPreference = (key, fallback) => { try { return localStorage.getItem(key) ?? fallback; } catch { return fallback; } };
const preferences = {
  target: readPreference('target', 'codex'),
  theme: readPreference('theme', 'dark'),
  private: readPreference('privacy', 'false') === 'true',
  auto: readPreference('auto', 'true') !== 'false',
  selected: readPreference('selected', 'default')
};
let data = { profiles: [], stats: {}, busy: true, installed: true };
let selected = preferences.selected, initialized = false, qaMode = false;
let pending = null, sequence = 0, formMode = 'add', formProfile = null, removeProfile = null;
let lastDetail = '', lastSelected = '', toastTimer, enterTimer;
const accountNodes = new Map(), bucketSelection = new Map(), openCooldown = new Map();
const persist = (key, value) => { if (!qaMode) { try { localStorage.setItem(key, String(value)); } catch {} } };
const send = (action, payload = {}) => {
  const message = { action, ...payload };
  window.chrome?.webview?.postMessage(message);
};
const targetLabel = () => data.target === 'freehand' ? 'Freehand' : data.target === 'codex-cli' ? 'Codex CLI' : 'Codex';
const selectedByTarget = new Map();
const profileFor = id => data.profiles.find(profile => profile.id === id);
const statsFor = id => data.stats[id];
const planName = stats => {
  const names = {free:'Free', go:'Go', plus:'Plus', pro:'Pro', prolite:'Pro Lite', promax:'Pro Max',
    team:'Team', business:'Business', enterprise:'Enterprise', edu:'Edu', edu_plus:'Edu Plus', edu_pro:'Edu Pro',
    self_serve_business_prolite:'Business', self_serve_business_usage_based:'Business', ent26:'Enterprise',
    enterprise_cbp_automation:'Enterprise', enterprise_cbp_usage_based:'Enterprise', sci:'Sci', sci_plus:'Sci Plus'};
  const buckets = stats?.buckets || [];
  const codex = buckets.find(bucket => bucket.limitId === 'codex');
  const candidates = [stats?.account?.planType, codex?.planType];
  for (const raw of candidates) {
    if (typeof raw !== 'string') continue;
    const plan = raw.trim().toLowerCase();
    if (plan && plan !== 'unknown') return names[plan] || plan.replaceAll('_', ' ');
  }
  return stats?.account?.type === 'apiKey' ? 'API key' : '—';
};
const emailText = stats => {
  if (stats?.account?.email) return preferences.private ? '••••••@••••' : stats.account.email;
  if (stats?.state === 'ready') return 'Почта не указана';
  if (stats?.state === 'signedOut') return 'Вход не выполнен';
  if (stats?.state === 'error') return 'Не удалось обновить';
  return data.busy ? 'Проверяем…' : 'Данные не загружены';
};
const plural = (n, one, few, many) => n % 10 === 1 && n % 100 !== 11 ? one : n % 10 >= 2 && n % 10 <= 4 && (n % 100 < 12 || n % 100 > 14) ? few : many;
const duration = minutes => {
  if (!Number.isFinite(minutes) || minutes <= 0) return null;
  if (minutes % 10080 === 0) { const n = minutes / 10080; return `${n} ${plural(n,'неделя','недели','недель')}`; }
  if (minutes % 1440 === 0) { const n = minutes / 1440; return `${n} ${plural(n,'день','дня','дней')}`; }
  if (minutes % 60 === 0) { const n = minutes / 60; return `${n} ${plural(n,'час','часа','часов')}`; }
  return `${minutes} ${plural(minutes,'минута','минуты','минут')}`;
};
const shortDuration = minutes => minutes === 10080 ? 'Неделя' : minutes > 0 && minutes % 1440 === 0 ? `${minutes / 1440} дн.` : minutes > 0 && minutes % 60 === 0 ? `${minutes / 60} ч` : minutes > 0 ? `${minutes} мин` : 'Период';
const remaining = window => Number.isFinite(window?.usedPercent) ? Math.max(0, Math.min(100, 100 - window.usedPercent)) : null;
const pretty = value => Number.isInteger(value) ? String(value) : value.toFixed(1);
const resetDate = timestamp => {
  if (!Number.isFinite(timestamp) || timestamp <= 0) return null;
  const date = new Date(timestamp * 1000);
  if (!Number.isFinite(date.getTime())) return null;
  return date.toLocaleString('ru-RU', { day:'numeric', month:'short', hour:'2-digit', minute:'2-digit' });
};
const defaultBucket = stats => stats?.buckets?.find(bucket => bucket.limitId === 'codex') || stats?.buckets?.[0];
const selectedBucket = stats => stats?.buckets?.find(bucket => bucket.limitId === bucketSelection.get(selected)) || defaultBucket(stats);
const meterStyle = value => `--pct:${value === null ? 0 : value / 100};--meter-color:var(${value !== null && value <= 5 ? '--danger' : value !== null && value <= 20 ? '--amber' : '--accent'})`;
function setText(element, value) { if (element.textContent !== String(value ?? '')) element.textContent = value ?? ''; }
function announce(text) { setText($('#announcer'), text); }
function toast(text, bad = false) {
  clearTimeout(toastTimer);
  setText($('#toast'), text);
  $('#toast').className = `toast visible${bad ? ' bad' : ''}`;
  toastTimer = setTimeout(() => { $('#toast').className = 'toast'; }, 3800);
}
function accountState(stats, opening, active) {
  if (opening) return '<span class="account-state"><span class="spinner" aria-hidden="true"></span>Открываем…</span>';
  if (stats?.state === 'ready') return `<span class="account-state ${active ? 'ready' : 'saved'}"><span class="state-dot" aria-hidden="true"></span>${active ? 'Текущий' : 'Сохранён'}</span>`;
  if (stats?.state === 'signedOut') return '<span class="account-state signed-out"><span class="state-dot" aria-hidden="true"></span>Нужен вход</span>';
  if (stats?.state === 'error') return '<span class="account-state error"><span class="state-dot" aria-hidden="true"></span>Ошибка проверки</span>';
  return `<span class="account-state">${data.busy ? '<span class="spinner" aria-hidden="true"></span>Проверяем' : 'Нет данных'}</span>`;
}
function bankedCount(stats) {
  const n = stats?.resetCredits?.availableCount;
  return Number.isInteger(n) && n >= 0 ? String(n) : '—';
}
function miniLimits(stats) {
  const bucket = defaultBucket(stats);
  if (stats?.state !== 'ready' || !bucket) return '';
  const windows = [bucket.primary, bucket.secondary].filter(window => remaining(window) !== null);
  if (!windows.length) return '';
  return `<div class="mini-limits">${windows.map(window => {
    const value = remaining(window);
    return `<div class="mini-window"><div class="mini-label"><span>${escapeHtml(shortDuration(window.windowDurationMins))}</span><span>${pretty(value)}%</span></div><div class="mini-track"><span class="track-fill" style="${meterStyle(value)}"></span></div></div>`;
  }).join('')}</div>`;
}
function avatarMarkup(profile) {
  if (profile.primary) return icon('user');
  return escapeHtml(Array.from(profile.name.trim())[0]?.toLocaleUpperCase('ru-RU') || 'П');
}
function selectProfile(id, save = true) {
  if (!profileFor(id)) return;
  selected = id;
  if (save) { preferences.selected = id; persist('selected', id); }
  render();
}
function renderAccounts() {
  const list = $('#accounts'), scroll = list.scrollTop;
  const term = $('#search').value.trim().toLocaleLowerCase('ru-RU');
  const rows = data.profiles.filter(profile => [profile.name, statsFor(profile.id)?.account?.email || ''].some(value => value.toLocaleLowerCase('ru-RU').includes(term)));
  const wanted = new Set(rows.map(profile => profile.id));
  for (const [id, node] of accountNodes) if (!wanted.has(id)) { node.remove(); accountNodes.delete(id); }
  let next = list.firstElementChild;
  for (const profile of rows) {
    let node = accountNodes.get(profile.id);
    if (!node) {
      node = document.createElement('article'); node.className = 'account-card'; node.dataset.id = profile.id; node.setAttribute('role', 'listitem');
      node.innerHTML = `<button class="account-main" data-open="${escapeHtml(profile.id)}"></button><button class="row-switch button" data-switch="${escapeHtml(profile.id)}"></button><button class="row-refresh icon-button" data-refresh="${escapeHtml(profile.id)}" aria-label="Проверить лимиты">${icon('refresh')}</button><button class="row-delete icon-button" data-remove="${escapeHtml(profile.id)}" aria-label="Удалить аккаунт">${icon('close')}</button>`;
      node.querySelector('.row-refresh').onclick = () => send('refreshProfile', {id:profile.id});
      accountNodes.set(profile.id, node);
    }
    if (node === next) next = next.nextElementSibling;
    else list.insertBefore(node, next);
    const stats = statsFor(profile.id), opening = pending?.action === 'open' && pending.profileId === profile.id;
    const main = node.querySelector('.account-main');
    const email = stats?.account?.email ? `<span class="profile-email">${escapeHtml(emailText(stats))}</span>` : '';
    const markup = `<div class="profile-row"><div class="profile-text"><span class="profile-name">${escapeHtml(profile.name)}${profile.id === data.activeId ? '<span class="current-mark" title="Текущий аккаунт" aria-label="Текущий аккаунт"></span>' : ''}</span>${email || `<span class="profile-email">${escapeHtml(emailText(stats))}</span>`}</div></div><span class="plan-inline">${escapeHtml(planName(stats))}</span>${miniLimits(stats) || `<span class="row-status">${accountState(stats, opening, profile.id === data.activeId)}</span>`}`;
    const fullMarkup = markup + `<span class="banked" title="Banked — доступные сбросы лимита">Сбросы <b>${bankedCount(stats)}</b></span>`;
    if (node._markup !== fullMarkup) { main.innerHTML = fullMarkup; node._markup = fullMarkup; }
    main.disabled = !!pending;
    main.setAttribute('aria-label', `Выбрать «${profile.name}», показать лимиты`);
    node.classList.toggle('selected', profile.id === selected);
    if (profile.id === selected) main.setAttribute('aria-current', 'true'); else main.removeAttribute('aria-current');
    const switchButton = node.querySelector('.row-switch');
    setText(switchButton, opening ? '…' : profile.id === data.activeId ? 'Открыть' : 'Переключить');
    switchButton.disabled = !!pending || !data.installed || !!data.needsRecovery;
    switchButton.title = `Открыть ${targetLabel()}: ${profile.name}`;
    const refreshButton = node.querySelector('.row-refresh');
    refreshButton.disabled = data.busy || !!pending || !data.installed || !!data.needsRecovery;
    refreshButton.title = `Проверить лимиты «${profile.name}»`;
    refreshButton.setAttribute('aria-label', refreshButton.title);
    const removeButton = node.querySelector('.row-delete');
    removeButton.disabled = !!pending || profile.id === data.activeId || !!data.needsRecovery;
    removeButton.title = profile.id === data.activeId ? 'Сначала переключитесь на другой аккаунт' : `Удалить «${profile.name}»`;

  }
  list.scrollTop = scroll;
  setText($('#count'), term ? `${rows.length} из ${data.profiles.length}` : data.profiles.length);
  list.hidden = rows.length === 0;
  $('#emptySearch').hidden = rows.length !== 0 || !initialized;
  const noAccounts = data.profiles.length === 0;
  setText($('#emptyTitle'), !data.installed ? `${targetLabel()} не найден` : noAccounts ? 'Добавьте аккаунт' : 'Ничего не найдено');
  setText($('#emptyDescription'), !data.installed ? data.installationError || 'Установите приложение и перезапустите SCAS.' : noAccounts ? `Войдите в ${targetLabel()}, чтобы сохранить аккаунт.` : 'Попробуйте другое имя или почту.');
  $('#resetSearch').hidden = noAccounts;
  $('#clearSearch').hidden = !$('#search').value;
}
function quotaMarkup(window, fallback) {
  const value = remaining(window), name = duration(window?.windowDurationMins) || fallback;
  const reset = resetDate(window?.resetsAt);
  return `<section class="quota-window${value === null ? ' unknown' : ''}"><h3 class="quota-title">${icon((window?.windowDurationMins || 0) >= 1440 ? 'calendar' : 'time')}<span>${escapeHtml(name)}</span></h3><div class="quota-value"><strong>${value === null ? '—' : pretty(value)}</strong>${value === null ? '' : '<span>%</span>'}</div><p class="quota-caption">${value === null ? 'Нет данных' : 'осталось'}</p><div class="limit-track" ${value === null ? '' : `role="progressbar" aria-label="Остаток за ${escapeHtml(name)}" aria-valuemin="0" aria-valuemax="100" aria-valuenow="${value}"`}><span class="track-fill" style="${meterStyle(value)}"></span></div><p class="reset-label">Восстановление</p><p class="reset-value">${escapeHtml(reset || 'Время не указано')}</p></section>`;
}
function noticeMarkup(kind, title, message, error = '') {
  return `<div class="notice"><div class="notice-icon" aria-hidden="true">${kind === 'loading' ? '<span class="spinner"></span>' : icon(kind === 'signedOut' ? 'user' : 'info')}</div><h3>${escapeHtml(title)}</h3><p>${escapeHtml(message)}</p>${kind === 'error' ? '<button class="button" data-retry>Повторить</button>' : ''}${error ? `<details><summary>Подробности</summary><p class="error-detail">${escapeHtml(error)}</p></details>` : ''}</div>`;
}
function renderDetails() {
  const profile = profileFor(selected) || data.profiles[0];
  if (!profile) { $('#detailsDialog').close(); return; }
  selected = profile.id;
  const stats = statsFor(selected), bucket = selectedBucket(stats);
  setText($('#detailName'), profile.name); setText($('#detailEmail'), emailText(stats));
  $('#detailEmail').hidden = !stats?.account?.email;
  const plan = planName(stats); $('#planDisplay').hidden = !plan; setText($('#detailPlan'), plan);
  const avatar = $('#detailAvatar');
  const avatarHtml = avatarMarkup(profile); if (avatar.innerHTML !== avatarHtml) avatar.innerHTML = avatarHtml;
  avatar.classList.toggle('initial', !profile.primary);
  setText($('#limitsTitle'), 'Лимиты');
  let updated = '';
  if (data.busy) updated = 'Обновляем…';
  else if (stats?.updatedAt && resetDate(stats.updatedAt)) updated = `${new Date(stats.updatedAt * 1000).toLocaleTimeString('ru-RU', { hour:'2-digit', minute:'2-digit' })}`;
  setText($('#updated'), updated);
  const buckets = stats?.buckets || [];
  $('#bucketControl').hidden = buckets.length < 2;
  const bucketOptions = buckets.map(item => `<option value="${escapeHtml(item.limitId || '')}">${escapeHtml(item.limitName || (item.limitId === 'codex' ? 'Codex' : item.limitId) || 'Основной')}</option>`).join('');
  if ($('#bucketSelect')._markup !== bucketOptions) { $('#bucketSelect').innerHTML = bucketOptions; $('#bucketSelect')._markup = bucketOptions; }
  if (bucket) $('#bucketSelect').value = bucket.limitId || '';
  let markup;
  if (stats?.state === 'ready' && bucket) {
    markup = `<div class="limit-grid">${quotaMarkup(bucket.primary, 'Основной период')}${quotaMarkup(bucket.secondary, 'Дополнительный период')}</div>`;
    const credits = bucket.credits;
    if (credits && (credits.unlimited || credits.hasCredits || (credits.balance != null && Number(credits.balance) > 0))) {
      markup += `<div class="credit-line"><span>Дополнительные кредиты</span><strong>${escapeHtml(credits.unlimited ? 'Без ограничений' : credits.balance != null ? credits.balance : 'Доступны')}</strong></div>`;
    }
    if (stats.limitError) markup += `<p class="form-error">${escapeHtml(stats.limitError)}</p>`;
  } else if (stats?.state === 'ready') {
    markup = noticeMarkup('unavailable', 'Лимиты недоступны', stats.limitError || 'Для этого аккаунта сервер пока не вернул лимиты.');
  } else if (stats?.state === 'signedOut') {
    markup = noticeMarkup('signedOut', 'Войдите в этот профиль', 'После входа здесь появятся почта, тариф и доступные лимиты.');
  } else if (stats?.state === 'error') {
    markup = noticeMarkup('error', 'Не удалось обновить данные', 'Проверьте подключение и попробуйте ещё раз.', stats.error || `Ответ от ${targetLabel()} не получен.`);
  } else if (data.busy) {
    markup = noticeMarkup('loading', 'Проверяем профиль', 'Получаем данные аккаунта…');
  } else {
    markup = noticeMarkup('error', 'Данные ещё не загружены', 'Обновите профиль, чтобы увидеть его лимиты.');
  }
  markup += `<div class="credit-line"><span>Banked-сбросы</span><strong>${bankedCount(stats)}</strong></div>`;
  if (lastDetail !== markup) { $('#detailContent').innerHTML = markup; lastDetail = markup; }
  if (lastSelected && lastSelected !== selected) {
    clearTimeout(enterTimer); $('#details').classList.remove('selection-enter');
    void $('#details').offsetWidth; $('#details').classList.add('selection-enter');
    enterTimer = setTimeout(() => $('#details').classList.remove('selection-enter'), 300);
  }
  lastSelected = selected;
  const opening = pending?.action === 'open' && pending.profileId === selected;
  const open = $('#openSelected'); open.disabled = !!pending || !data.installed || !!data.needsRecovery;
  open.classList.toggle('is-pending', opening);
  const openMarkup = opening ? `<span class="spinner" aria-hidden="true"></span><span>${escapeHtml(pending.message || 'Переключаем…')}</span>` : `${icon('arrow')}<span>${selected === data.activeId ? `Открыть ${targetLabel()}` : stats?.state === 'signedOut' ? 'Войти и выбрать' : 'Переключить'}</span>`;
  open.title = selected === data.activeId ? `Открыть ${targetLabel()}` : `Перезапустить ${targetLabel()} с этим аккаунтом. Локальные чаты и проекты останутся.`;
  if (open._markup !== openMarkup) { open.innerHTML = openMarkup; open._markup = openMarkup; }
  const workspace = stats?.account?.workspaceName;
  $('#detailWorkspace').hidden = !workspace;
  setText($('#detailWorkspace'), workspace || '');
  $('#reloginBtn').hidden = data.target === 'freehand';
  $('#reloginBtn').disabled = !!pending || !data.installed || !!data.needsRecovery;
  $('#renameBtn').disabled = !!pending; $('#folderSelected').disabled = false;
  $('#removeBtn').disabled = !!pending || !profile || selected === data.activeId || !!data.needsRecovery;
  $('#removeBtn').title = selected === data.activeId ? 'Сначала переключитесь на другой аккаунт' : 'Удалить из списка и убрать сохранённый вход';
}
function render() {
  renderAccounts(); renderDetails();
  $('#targetSelect').value = data.target || preferences.target;
  $('#targetSelect').disabled = !!pending || !!data.actionBusy;
  $('#targetSelect').title = data.target === 'freehand' && data.freehandPortVerified ? 'Freehand (Unofficial Windows) — Windows-порт проверен' : targetLabel();
  $('#installationNotice').hidden = data.installed !== false;
  setText($('#installationNotice'), data.installationError || `${targetLabel()} не установлен.`);
  $('#refreshBtn').disabled = data.busy; $('#refreshBtn').classList.toggle('loading', data.busy);
  $('#refreshBtn').setAttribute('aria-busy', String(data.busy));
  $('#autoBtn').setAttribute('aria-checked', String(preferences.auto));
  $('#addBtn').disabled = !!pending || !data.installed || !!data.needsRecovery;
  $('#recoveryBanner').hidden = !data.needsRecovery;
  $('#recoverBtn').disabled = !!pending;
  $('#cancelAction').hidden = !pending;
  $('#cancelAction').disabled = pending?.cancellable === false || !!pending?.cancelling;
  if (pending && $('#nameDialog').open) $('#cancelName').disabled = pending.cancellable === false || !!pending.cancelling;
  $('#privacyBtn').setAttribute('aria-pressed', String(preferences.private));
  const privacyLabel = preferences.private ? 'Показать почту' : 'Скрыть почту';
  $('#privacyBtn').title = privacyLabel; $('#privacyBtn').setAttribute('aria-label', privacyLabel);
  const themeLabel = preferences.theme === 'dark' ? 'Включить светлую тему' : 'Включить тёмную тему';
  $('#themeBtn').title = themeLabel; $('#themeBtn').setAttribute('aria-label', themeLabel);
}
function applyTheme(save = false) {
  document.documentElement.dataset.theme = preferences.theme;
  if (save) persist('theme', preferences.theme);
  send('theme', { dark:preferences.theme === 'dark' });
}
function clearSearch() { $('#search').value = ''; renderAccounts(); $('#search').focus(); }
function beginOperation(action, payload) {
  if (pending) return false;
  const requestId = `action-${++sequence}`;
  pending = { requestId, action, profileId:payload.id || '', name:payload.name || '' };
  render();
  if (action === 'add' || action === 'rename') setFormPending(true);
  send(action, { ...payload, requestId });
  return true;
}
function requestOpen(id) {
  if (!profileFor(id) || pending || !data.installed || data.needsRecovery || Date.now() - (openCooldown.get(id) || 0) < 1200) return;
  selectProfile(id); openCooldown.set(id, Date.now());
  beginOperation('open', { id });
}
function setFormPending(value) {
  $('#credentials').disabled = value; $('#accountName').disabled = value; $('#cancelName').disabled = false; $('#saveName').disabled = value;
  const text = value ? pending?.message || 'Сохраняем…' : formMode === 'add' ? 'Добавить и войти' : 'Сохранить';
  setText($('#saveName'), text); $('#nameForm').setAttribute('aria-busy', String(value));
}
function nameDialog(mode) {
  if (pending) return;
  formMode = mode; formProfile = profileFor(selected);
  setText($('#dialogTitle'), mode === 'add' ? 'Добавить аккаунт' : 'Изменить имя');
  setText($('#dialogDesc'), mode === 'add' ? data.target === 'codex-cli' ? 'Общий вход с приложением Codex. После входа откроется терминал.' : `Вход ${targetLabel()} в браузере. Локальные чаты сохранятся.` : 'Это имя видно только в списке аккаунтов.');
  $('#credentialsRow').hidden = mode !== 'add'; $('#credentials').value = '';
  $('#accountName').value = mode === 'add' ? '' : formProfile?.name || '';
  $('#accountName').setAttribute('aria-invalid', 'false'); setText($('#formError'), '');
  setText($('#nameCount'), `${$('#accountName').value.length} / 60`); setFormPending(false);
  $('#nameDialog').showModal(); $('#accountName').focus(); $('#accountName').select();
}
function handleActionResult(message) {
  if (!pending || message.requestId !== pending.requestId) return;
  const operation = pending; pending = null;
  const isForm = operation.action === 'add' || operation.action === 'rename';
  if (isForm) setFormPending(false);
  if (!message.ok) {
    if (isForm && $('#nameDialog').open) {
      setText($('#formError'), message.message || 'Не удалось сохранить. Попробуйте ещё раз.');
      $('#accountName').setAttribute('aria-invalid', 'true'); $('#accountName').focus();
    } else toast(message.message || 'Не удалось открыть профиль.', true);
    render(); return;
  }
  if (isForm) { $('#credentials').value = ''; $('#nameDialog').close(); }
  if (message.id && profileFor(message.id)) selectProfile(message.id);
  if (operation.action === 'rename') {
    const profile = profileFor(message.id); if (profile) profile.name = message.name || operation.name;
  } else if (operation.action === 'relogin') {
    toast('Вход обновлён');
  } else if (operation.action === 'remove') {
    data.profiles = data.profiles.filter(profile => profile.id !== operation.profileId);
    delete data.stats[operation.profileId];
    if (!profileFor(selected)) selectProfile(data.profiles[0]?.id);
    $('#detailsDialog').close();
    toast('Аккаунт удалён');
  } else {
    if (message.warning) toast(message.warning, true);
    else toast(operation.action === 'recover' ? 'Предыдущий вход восстановлен' : message.switched ? `Выбран «${message.name || profileFor(message.id)?.name || 'аккаунт'}»` : `Открываем «${message.name || profileFor(message.id)?.name || 'аккаунт'}»`);
    setTimeout(() => send('refresh'), 5000);
  }
  render();
}
function receive(message) {
  if (!message || typeof message !== 'object') return;
  if (message.type === 'state') {
    const nextTarget = message.target || 'codex';
    if (nextTarget !== (data.target || 'codex')) {
      selectedByTarget.set(data.target || 'codex', selected);
      selected = selectedByTarget.get(nextTarget) || 'default';
      for (const node of accountNodes.values()) node.remove(); accountNodes.clear();
      lastDetail = ''; lastSelected = ''; $('#search').value = '';
    }
    preferences.target = nextTarget; persist('target', nextTarget);
    data = { ...message, target:nextTarget, profiles:message.profiles || [], stats:message.stats || {} };
    if (!initialized) {
      qaMode = !!message.qaMode;
      if (message.themeOverride === 'light' || message.themeOverride === 'dark') preferences.theme = message.themeOverride;
      if (message.privateShot) preferences.private = true;
      if (message.initialProfile && profileFor(message.initialProfile)) selected = message.initialProfile;
      initialized = true; applyTheme();
    }
    if (!profileFor(selected)) selected = data.profiles[0]?.id || 'default';
    render();
  } else if (message.type === 'actionProgress' && pending?.requestId === message.requestId) {
    pending.message = message.message; pending.cancellable = message.cancellable;
    if ($('#nameDialog').open) setFormPending(true);
    render();
  } else if (message.type === 'actionResult') handleActionResult(message);
  else if (message.type === 'error') toast(message.message, true);
}
$('#accounts').addEventListener('click', event => {
  const switchButton = event.target.closest('[data-switch]');
  if (switchButton && !switchButton.disabled) { requestOpen(switchButton.dataset.switch); return; }
  const removeButton = event.target.closest('[data-remove]');
  if (removeButton && !removeButton.disabled) { selectProfile(removeButton.dataset.remove); $('#removeBtn').click(); return; }
  const inspect = event.target.closest('[data-inspect]');
  if (inspect) { selectProfile(inspect.dataset.inspect); announce(`Лимиты: ${profileFor(selected)?.name}`); return; }
  const main = event.target.closest('[data-open]'); if (main && !main.disabled) { selectProfile(main.dataset.open); $('#detailsDialog').showModal(); }
});
$('#accounts').addEventListener('keydown', event => {
  if (!['ArrowUp','ArrowDown','Home','End'].includes(event.key) || !event.target.matches('.account-main')) return;
  const buttons = [...$('#accounts').querySelectorAll('.account-main:not(:disabled)')];
  const index = buttons.indexOf(event.target); if (index < 0) return;
  const next = event.key === 'Home' ? 0 : event.key === 'End' ? buttons.length - 1 : Math.max(0, Math.min(buttons.length - 1, index + (event.key === 'ArrowDown' ? 1 : -1)));
  event.preventDefault(); selectProfile(buttons[next].dataset.open);
  buttons[next].focus({ preventScroll:true }); buttons[next].scrollIntoView({ block:'nearest' });
});
$('#closeDetails').onclick = () => $('#detailsDialog').close();
$('#openSelected').onclick = () => requestOpen(selected);
$('#reloginBtn').onclick = () => {
  if (beginOperation('relogin', {id:selected})) $('#detailsDialog').close();
};
$('#renameBtn').onclick = () => nameDialog('rename');
$('#removeBtn').onclick = () => {
  const profile = profileFor(selected);
  if (!profile || $('#removeBtn').disabled) return;
  removeProfile = profile.id;
  setText($('#removeDesc'), `«${profile.name}» будет удалён из списка вместе с сохранённым входом. Локальные чаты и проекты останутся.`);
  $('#removeDialog').showModal(); $('#cancelRemove').focus();
};
$('#cancelRemove').onclick = () => $('#removeDialog').close();
$('#confirmRemove').onclick = () => {
  if (pending || !profileFor(removeProfile)) return;
  if (beginOperation('remove', { id:removeProfile })) $('#removeDialog').close();
};
$('#addBtn').onclick = () => nameDialog('add');
$('#folderSelected').onclick = () => send('folder', { id:selected });
$('#detailContent').onclick = event => { if (event.target.closest('[data-retry]')) send('refresh'); };
$('#bucketSelect').onchange = event => { bucketSelection.set(selected, event.target.value); renderDetails(); };
$('#refreshBtn').onclick = () => send('refresh');
$('#search').oninput = renderAccounts;
$('#clearSearch').onclick = $('#resetSearch').onclick = clearSearch;
$('#credentials').addEventListener('paste', event => {
  const pasted = event.clipboardData?.getData('text');
  if (!pasted || !/[\r\n\t]/.test(pasted)) return;
  try { const parsed = parseCredentials(pasted); event.preventDefault(); $('#credentials').value = JSON.stringify(parsed); }
  catch { event.preventDefault(); setText($('#formError'), 'Не удалось распознать поля. Используйте JSON с email, password, secret.'); }
});
$('#accountName').oninput = () => {
  setText($('#nameCount'), `${$('#accountName').value.length} / 60`);
  if ($('#accountName').getAttribute('aria-invalid') === 'true') { $('#accountName').setAttribute('aria-invalid','false'); setText($('#formError'),''); }
};
function cancelOperation() { if (pending && pending.cancellable !== false) { pending.cancelling = true; send('cancelAction'); render(); } }
$('#cancelAction').onclick = cancelOperation;
$('#recoverBtn').onclick = () => beginOperation('recover', {});
$('#cancelName').onclick = () => { if (pending) cancelOperation(); else { $('#credentials').value = ''; $('#nameDialog').close(); } };
$('#nameDialog').addEventListener('cancel', event => { if (pending) event.preventDefault(); else $('#credentials').value = ''; });
$('#nameForm').onsubmit = event => {
  event.preventDefault(); if (pending) return;
  let credentials;
  if (formMode === 'add' && $('#credentials').value.trim()) {
    try { credentials = parseCredentials($('#credentials').value); }
    catch (error) { setText($('#formError'), error.message); return; }
  }
  const name = $('#accountName').value.trim() || credentials?.email || '';
  if (!name || name.length > 60 || /[\x00-\x1f]/.test(name)) {
    setText($('#formError'), 'Введите имя длиной от 1 до 60 символов.');
    $('#accountName').setAttribute('aria-invalid','true'); $('#accountName').focus(); return;
  }
  beginOperation(formMode === 'add' ? 'add' : 'rename', { id:formProfile?.id || selected, name, ...(credentials ? {credentials} : {}) });
  $('#credentials').value = '';
};
$('#themeBtn').onclick = () => { preferences.theme = preferences.theme === 'dark' ? 'light' : 'dark'; applyTheme(true); render(); };
$('#privacyBtn').onclick = () => { preferences.private = !preferences.private; persist('privacy',preferences.private); render(); };
$('#autoBtn').onclick = () => { preferences.auto = !preferences.auto; persist('auto',preferences.auto); render(); };
$('#settingsBtn').onclick = () => $('#settingsDialog').showModal();
$('#closeSettings').onclick = () => $('#settingsDialog').close();
$('#helpBtn').onclick = () => { $('#settingsDialog').close(); $('#helpDialog').showModal(); };
$('#closeHelp').onclick = () => $('#helpDialog').close();
document.addEventListener('keydown', event => {
  if ((event.ctrlKey || event.metaKey) && event.key.toLowerCase() === 'f' && !document.querySelector('dialog[open]')) { event.preventDefault(); $('#search').focus(); $('#search').select(); }
  else if (event.key === 'Escape' && !document.querySelector('dialog[open]') && $('#search').value) clearSearch();
});
setInterval(() => { if (preferences.auto && !data.busy && document.visibilityState === 'visible') send('refresh'); }, 60000);
window.chrome?.webview?.addEventListener('message', event => receive(event.data));

$('#targetSelect').onchange = event => { if (!pending) send('target', {target:event.target.value}); };
applyTheme(); render(); send('ready', {target:preferences.target});
