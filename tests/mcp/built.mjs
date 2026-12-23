// The folder made by the web build, which these tests check as it will be used.
import path from 'node:path';
export const MCP = path.resolve(process.env.PE_MCP_DIR ?? path.join(import.meta.dirname, '../../build-web/mcp'));
