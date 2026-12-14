import fs from 'node:fs';
import path from 'node:path';

const ROOT = process.cwd();
const IGNORED_DIRS = new Set([
  'node_modules',
  '.git',
  '.pio',
  '.venv',
  '__pycache__',
  '.pytest_cache',
  '.ruff_cache',
  'dist',
  'data',
  'coverage',
  'stitch_vaccine_carrier_telemetry_dashboard',
]);
const IGNORED_REL_PREFIXES = ['firmware/test/', 'firmware\\test\\'];
const IGNORED_FILES = new Set([
  'package-lock.json',
  'stitch_vaccine_carrier_telemetry_dashboard.zip',
  'security-check.mjs',
]);

const FORBIDDEN_FILES = ['.env', '.env.local', '.env.production'];

const SECRET_PATTERNS = [
  { name: 'AWS Access Key ID', regex: /\bAKIA[0-9A-Z]{16}\b/ },
  { name: 'GitHub Personal Access Token', regex: /\bgh[pousr]_[A-Za-z0-9_]{20,}\b/ },
  { name: 'Private Key Block', regex: /-----BEGIN (?:RSA |EC |OPENSSH |DSA )?PRIVATE KEY-----/ },
  { name: 'Stripe / OpenAI Live Key', regex: /\bsk_(?:live|test)_[A-Za-z0-9]{16,}\b/ },
  { name: 'Twilio Account SID', regex: /\bAC[a-f0-9]{32}\b/ },
  { name: 'International Phone Number', regex: /\+\d{1,3}[\s-]?\d{3}[\s-]?\d{3}[\s-]?\d{3,4}\b/ },
];

const findings = [];

function walk(dir) {
  const entries = fs.readdirSync(dir, { withFileTypes: true });
  for (const entry of entries) {
    const fullPath = path.join(dir, entry.name);
    const relPath = path.relative(ROOT, fullPath);

    if (entry.isDirectory()) {
      if (!IGNORED_DIRS.has(entry.name)) {
        walk(fullPath);
      }
      continue;
    }

    if (FORBIDDEN_FILES.includes(entry.name)) {
      // Allow local .env during local dev, only warn unless CI is running
      if (process.env.CI === 'true') {
        findings.push(`${relPath}: forbidden environment file present in CI workspace`);
      }
      continue;
    }

    if (IGNORED_REL_PREFIXES.some((prefix) => relPath.startsWith(prefix))) {
      continue;
    }

    if (IGNORED_FILES.has(entry.name)) {
      continue;
    }

    const ext = path.extname(entry.name).toLowerCase();
    if (['.png', '.jpg', '.jpeg', '.gif', '.ico', '.zip', '.db', '.woff2'].includes(ext)) {
      continue;
    }

    const content = fs.readFileSync(fullPath, 'utf8');
    const lines = content.split(/\r?\n/);

    for (let i = 0; i < lines.length; i += 1) {
      const line = lines[i];
      for (const pattern of SECRET_PATTERNS) {
        if (pattern.regex.test(line)) {
          findings.push(`${relPath}:${i + 1}: matched ${pattern.name}`);
        }
      }
    }
  }
}

walk(ROOT);

if (findings.length > 0) {
  console.error('[security:check] Potential secrets or sensitive data detected:');
  for (const finding of findings) {
    console.error(`  - ${finding}`);
  }
  process.exit(1);
}

console.log(
  '[security:check] Passed: no hardcoded credentials, private keys, or phone numbers found.',
);
