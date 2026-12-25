INSERT INTO instruments (id, symbol, tick_size) VALUES
  (0, 'ALFA', 0.0100), (1, 'BRVO', 0.0100), (2, 'CHRL', 0.0200), (3, 'DLTA', 0.0500), (4, 'ECHO', 0.0100)
ON CONFLICT (id) DO NOTHING;
