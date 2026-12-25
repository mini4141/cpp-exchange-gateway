# One image: the Angular console is built first and served by the Fastify backend.
FROM node:22-bookworm-slim AS base
RUN npm install -g pnpm@10.20.0 && npm cache clean --force

FROM base AS console
WORKDIR /console
COPY console/package.json console/pnpm-lock.yaml console/pnpm-workspace.yaml ./
RUN pnpm install --frozen-lockfile
COPY console/ ./
RUN pnpm build

FROM base AS bff
WORKDIR /bff
COPY bff/package.json bff/pnpm-lock.yaml bff/pnpm-workspace.yaml ./
RUN pnpm install --frozen-lockfile
COPY bff/ ./
RUN pnpm typecheck && pnpm test && pnpm build

FROM bff AS bff-prod
RUN pnpm prune --prod

FROM node:22-bookworm-slim
WORKDIR /app
ENV NODE_ENV=production STATIC_DIR=/app/public
# The directory must exist first: ADD would create it with the file's mode.
RUN mkdir -p /etc/ssl
ADD --chmod=644 https://truststore.pki.rds.amazonaws.com/ap-southeast-2/ap-southeast-2-bundle.pem /etc/ssl/rds.pem
COPY --from=bff-prod /bff/node_modules node_modules
COPY --from=bff-prod /bff/dist dist
COPY --from=bff-prod /bff/package.json .
COPY --from=console /console/dist public
USER node
EXPOSE 8080
HEALTHCHECK --interval=5s --timeout=2s --retries=10 CMD node -e "fetch('http://localhost:8080/healthz').then(r=>process.exit(r.ok?0:1),()=>process.exit(1))"
CMD ["node", "dist/main.js"]
