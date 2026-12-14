/// <reference types="vite/client" />

interface ImportMetaEnv {
  readonly VITE_API_BASE_URL?: string;
  readonly VITE_DEMO_INGEST_KEY?: string;
}

interface ImportMeta {
  readonly env: ImportMetaEnv;
}
