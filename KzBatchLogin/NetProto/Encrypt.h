#ifndef __ENCRYPT__
#define __ENCRYPT__

#include "BlowFish.h"
#include "Rijndael.h"
#include "XOR256.h"

class CEncrypt
{
public:
	enum EncryptEnum
	{
		Encrypt_XOR256,				//异或简单模式
		Encrypt_BlowFish_ECB,		//BlowFish的ECB模式
		Encrypt_BlowFish_CBC,		//BlowFish的CBC模式
		Encrypt_BlowFish_CFB,		//BlowFish的CFB模式
		Encrypt_AES_ECB,			//AES的ECB模式
		Encrypt_AES_CBC,			//AES的CBC模式
		Encrypt_AES_CFB,			//AES的CFB模式
		Encrypt_MaxNum
	};
	bool MakeKey(EncryptEnum type, const char* KeyValue);
	bool Encrypt(char* InString, char* OutString, int BufferLen);
	bool Decrypt(char* InString, char* OutString, int BufferLen);
private:
	EncryptEnum m_type;
	char PublicKey[33];			//密钥
	char XORKey[257];			//异或256密钥
};

#endif