import crypto from 'node:crypto';
import type { NextFunction, Request, Response } from 'express';

function extractApiKey(req: Request): string | null {
  const authHeader = req.header('authorization');
  if (authHeader) {
    const match = /^Bearer\s+(.+)$/i.exec(authHeader.trim());
    if (match && match[1]) {
      return match[1].trim();
    }
  }

  const apiKeyHeader = req.header('x-api-key');
  if (apiKeyHeader && apiKeyHeader.trim().length > 0) {
    return apiKeyHeader.trim();
  }

  return null;
}

function timingSafeMatch(provided: string, expected: string): boolean {
  const providedHash = crypto.createHash('sha256').update(provided).digest();
  const expectedHash = crypto.createHash('sha256').update(expected).digest();
  return crypto.timingSafeEqual(providedHash, expectedHash);
}

export function createIngestAuthMiddleware(expectedApiKey: string) {
  return (req: Request, res: Response, next: NextFunction): void => {
    const provided = extractApiKey(req);
    if (!provided || !timingSafeMatch(provided, expectedApiKey)) {
      res.status(401).json({
        error: 'unauthorized',
        message: 'Valid API key required via Authorization: Bearer <key> or X-API-Key header.',
      });
      return;
    }

    next();
  };
}
