-- Functions(partygun-func-rh1106)が、パスワード無しの自分の身元(マネージドID)でDBに入れるようにする
-- 読み書きだけできればよいので、表を作り変える権限は渡さない
IF NOT EXISTS (SELECT 1 FROM sys.database_principals WHERE name = N'partygun-func-rh1106')
BEGIN
    CREATE USER [partygun-func-rh1106] FROM EXTERNAL PROVIDER;
END;
ALTER ROLE db_datareader ADD MEMBER [partygun-func-rh1106];
ALTER ROLE db_datawriter ADD MEMBER [partygun-func-rh1106];
