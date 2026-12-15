from __future__ import annotations

from collections.abc import Callable
from contextlib import asynccontextmanager
from datetime import UTC, datetime

from fastapi import FastAPI, HTTPException, Request, status
from fastapi.exceptions import RequestValidationError
from fastapi.middleware.cors import CORSMiddleware
from fastapi.responses import FileResponse, JSONResponse
from fastapi.staticfiles import StaticFiles

from backend.app.api.v1.router import api_v1_router
from backend.app.core.config import API_CONTRACT_VERSION, Settings, load_settings
from backend.app.db.store import TelemetryStore


def _default_clock_ms() -> int:
    return int(datetime.now(tz=UTC).timestamp() * 1000)


def create_app(
    *,
    settings: Settings | None = None,
    store: TelemetryStore | None = None,
    clock: Callable[[], int] | None = None,
) -> FastAPI:
    cfg = settings or load_settings()
    telemetry_store = store or TelemetryStore(
        database_path=cfg.database_path,
        stale_threshold_seconds=cfg.stale_threshold_seconds,
    )
    owns_store = store is None

    @asynccontextmanager
    async def lifespan(_app: FastAPI):
        if (
            cfg.auto_seed_on_empty
            and cfg.simulator_enabled
            and telemetry_store.count_all_readings() == 0
        ):
            telemetry_store.seed_simulated_fixtures(now_ms=(clock or _default_clock_ms)())
        try:
            yield
        finally:
            if owns_store:
                telemetry_store.close()

    app = FastAPI(
        title="Vaccine Carrier Telemetry API",
        version=API_CONTRACT_VERSION,
        description=(
            "FastAPI backend for the ESP32 Vaccine Carrier cold-chain monitoring prototype. "
            "Not a certified medical device."
        ),
        lifespan=lifespan,
    )

    app.state.settings = cfg
    app.state.store = telemetry_store
    app.state.clock = clock or _default_clock_ms

    app.add_middleware(
        CORSMiddleware,
        allow_origins=cfg.cors_origins,
        allow_origin_regex=cfg.cors_origin_regex,
        allow_credentials=False,
        allow_methods=["*"],
        allow_headers=["*"],
    )

    @app.middleware("http")
    async def add_security_headers(request: Request, call_next):
        response = await call_next(request)
        response.headers.setdefault("X-Content-Type-Options", "nosniff")
        response.headers.setdefault("X-Frame-Options", "DENY")
        response.headers.setdefault("Referrer-Policy", "strict-origin-when-cross-origin")
        return response

    @app.exception_handler(RequestValidationError)
    async def validation_exception_handler(
        _request: Request, exc: RequestValidationError
    ) -> JSONResponse:
        details = []
        for err in exc.errors():
            loc = [str(part) for part in err.get("loc", ()) if part != "body"]
            details.append(
                {
                    "path": ".".join(loc) if loc else "body",
                    "message": err.get("msg", "Invalid value"),
                }
            )
        return JSONResponse(
            status_code=status.HTTP_400_BAD_REQUEST,
            content={
                "error": "validation_error",
                "message": "Telemetry payload failed contract validation.",
                "details": details,
            },
        )

    @app.exception_handler(HTTPException)
    async def http_exception_handler(_request: Request, exc: HTTPException) -> JSONResponse:
        if isinstance(exc.detail, dict):
            return JSONResponse(status_code=exc.status_code, content=exc.detail)
        return JSONResponse(
            status_code=exc.status_code,
            content={"error": "http_error", "message": str(exc.detail)},
        )

    @app.exception_handler(Exception)
    async def unhandled_exception_handler(_request: Request, _exc: Exception) -> JSONResponse:
        return JSONResponse(
            status_code=status.HTTP_500_INTERNAL_SERVER_ERROR,
            content={
                "error": "internal_server_error",
                "message": "An unexpected server error occurred.",
            },
        )

    app.include_router(api_v1_router)

    # Serve built React frontend bundle in combined production deployments when present
    if cfg.frontend_dist_dir.is_dir():
        assets_dir = cfg.frontend_dist_dir / "assets"
        if assets_dir.is_dir():
            app.mount("/assets", StaticFiles(directory=str(assets_dir)), name="assets")

        index_html = cfg.frontend_dist_dir / "index.html"

        @app.get("/{full_path:path}", include_in_schema=False)
        def serve_spa(full_path: str):
            if full_path.startswith("api/"):
                return JSONResponse(
                    status_code=status.HTTP_404_NOT_FOUND,
                    content={"error": "not_found", "message": "API endpoint not found."},
                )
            candidate = (cfg.frontend_dist_dir / full_path).resolve()
            if (
                candidate.is_file()
                and str(candidate).startswith(str(cfg.frontend_dist_dir.resolve()))
            ):
                return FileResponse(candidate)
            if index_html.is_file():
                return FileResponse(index_html)
            return JSONResponse(
                status_code=status.HTTP_404_NOT_FOUND,
                content={"error": "not_found", "message": "Resource not found."},
            )
    else:

        @app.get("/", include_in_schema=False)
        def root_info() -> dict:
            return {
                "service": "vaccine-carrier-api",
                "status": "ok",
                "contract_version": API_CONTRACT_VERSION,
                "health": "/api/v1/health",
                "docs": "/docs",
            }

    return app


app = create_app()
