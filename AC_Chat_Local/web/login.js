'use strict';

const element = id => document.getElementById(id);
const form = element('login-form');
const submit = element('login-submit');
const message = element('login-message');
const password = element('login-password');
const confirmation = element('confirm-password');
const toggle = element('login-create-submit');
let mode = 'login';

function show(modeToShow) {
  mode = modeToShow;
  const creating = mode !== 'login';
  const title = mode === 'setup' ? 'Tạo tài khoản quản trị' : creating ? 'Tạo tài khoản' : 'Đăng nhập';
  document.title = `${title} · Smart Room`;
  element('login-title').textContent = title;
  element('login-description').textContent = mode === 'setup'
    ? 'Tạo tài khoản quản trị đầu tiên. Mật khẩu cần từ 15 ký tự.'
    : creating ? 'Mật khẩu cần từ 15 ký tự. Tài khoản mới có quyền xem Smart Room.'
      : 'Dùng tài khoản Smart Room để vào hệ thống.';
  form.action = `/api/auth/${mode}`;
  password.minLength = creating ? 15 : 0;
  password.autocomplete = creating ? 'new-password' : 'current-password';
  password.value = confirmation.value = '';
  confirmation.disabled = !creating;
  confirmation.required = creating;
  element('confirm-password-fields').hidden = !creating;
  element('login-create').hidden = mode === 'setup';
  element('login-create-prompt').textContent = creating ? 'Đã có tài khoản?' : 'Chưa có tài khoản?';
  toggle.textContent = creating ? 'Đăng nhập' : 'Tạo tài khoản';
  submit.textContent = creating ? 'Tạo tài khoản' : 'Đăng nhập';
  message.textContent = '';
}

toggle.onclick = () => { show(mode === 'login' ? 'register' : 'login'); form.elements.username.focus(); };
form.addEventListener('submit', async event => {
  event.preventDefault();
  if (mode !== 'login' && confirmation.value !== password.value) {
    message.textContent = 'Hai mật khẩu chưa trùng nhau.';
    confirmation.focus();
    return;
  }
  submit.disabled = toggle.disabled = true;
  message.textContent = '';
  try {
    const response = await fetch(form.action, {method: 'POST', headers: {'Content-Type': 'application/json'},
      body: JSON.stringify({username: form.elements.username.value.trim(), password: password.value})});
    const data = await response.json();
    if (!response.ok) {
      if (mode === 'setup' && (response.status === 403 || response.status === 409)) {
        window.location.reload();
        return;
      }
      throw new Error(data.message || 'Chưa vào được Smart Room.');
    }
    window.location.replace('/');
  } catch (error) {
    message.textContent = error.message;
  } finally {
    submit.disabled = toggle.disabled = false;
  }
});

(async () => {
  try {
    const response = await fetch('/api/auth/bootstrap', {cache: 'no-store'});
    if (!response.ok) throw new Error('Chưa truy cập được kho tài khoản.');
    const {setup} = await response.json();
    show(setup ? 'setup' : 'login');
    submit.disabled = false;
  } catch (error) {
    message.textContent = error.message;
  }
})();
