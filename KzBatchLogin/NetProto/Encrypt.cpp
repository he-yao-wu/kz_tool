#include <cstring>
#include "Encrypt.h"
//#include "themidasdk.h"

bool CEncrypt::MakeKey(EncryptEnum type, const char* KeyValue)
{
	if(type>=Encrypt_MaxNum)
		return false;
	m_type = type;		

	if(!KeyValue || !KeyValue[0])
		return false;

	int nlen = (int)strlen(KeyValue);

	if(type== Encrypt_XOR256)		//因为异或太简单，所以密钥长度为2048bit
	{
		memset(XORKey,0,257);
		memcpy(XORKey,KeyValue,nlen);
	}
	else							//密钥长度为256bit
	{		
		if( nlen>32 || nlen<=0)
			return false;
		memset(PublicKey,0,33);
		memcpy(PublicKey, KeyValue,nlen);
	}
	return true;
}

bool CEncrypt::Encrypt(char* InString, char* OutString, int BufferLen)
{
	//ENCODE_START 
	try
	{
		//异或简单模式加密算法
		if(m_type == Encrypt_XOR256)
		{
			//初始化OutString
			memset(OutString,0,BufferLen);

			CXOR256 oXOR256(XORKey,256);			
			oXOR256.Crypt(InString,OutString,BufferLen);
			return true;
		}

		//BlowFish加密算法
		if(m_type == Encrypt_BlowFish_ECB || m_type==Encrypt_BlowFish_CBC || m_type==Encrypt_BlowFish_CFB)
		{			
			//如果源字符串长度小于8，直接简单异或
			if(BufferLen<8)
			{
				memcpy(OutString,InString,BufferLen);
				char* pB = OutString;
				for (int i=0; i<BufferLen; i++)
					*pB++ ^= 0x5b;
				return true;
			}

			int iType = 0;
			if(m_type == Encrypt_BlowFish_ECB)
				iType = CBlowFish::ECB;
			else if (m_type == Encrypt_BlowFish_CBC)
				iType = CBlowFish::CBC;
			else
				iType = CBlowFish::CFB;
			
			//如果待加密字符串长度不为8的倍数
			if(BufferLen%8!=0)
			{
				memcpy(OutString,InString,BufferLen);

				int nLen = BufferLen - BufferLen%8 + 1;

				char* srcStr = new char[nLen];
				char* objStr = new char[nLen];
				memset(objStr,0,nLen);

				for(int i=0 ;i<nLen;i++)
					srcStr[i] = InString != 0 ? *InString++ : 0;

				CBlowFish oBlowFish((unsigned char*)PublicKey, 32);
				oBlowFish.Encrypt((unsigned char*)srcStr,(unsigned char*)objStr,nLen-1,iType);

				memcpy(OutString,objStr,nLen-1);

				delete[] srcStr;
				delete[] objStr;
			}
			else
			{
				//初始化OutString
				memset(OutString,0,BufferLen);

				CBlowFish oBlowFish((unsigned char*)PublicKey, 32);
				oBlowFish.Encrypt((unsigned char*)InString,(unsigned char*)OutString,BufferLen,iType);
			}
			return true;
		}

		//AES加密算法
		if(m_type == Encrypt_AES_ECB || m_type==Encrypt_AES_CBC || m_type==Encrypt_AES_CFB)
		{
			//如果源字符串长度小于32，直接简单异或
			if(BufferLen<32)
			{
				memcpy(OutString,InString,BufferLen);
				char* pB = OutString;
				for (int i=0; i<BufferLen; i++)
					*pB++ ^= 0x6a;
				return true;
			}

			int iType = 0;
			if(m_type == Encrypt_AES_ECB)
				iType = CRijndael::ECB;
			else if (m_type == Encrypt_AES_CBC)
				iType = CRijndael::CBC;
			else
				iType = CRijndael::CFB;
			
			//如果待加密字符串长度不为32的倍数
			if(BufferLen%32!=0)
			{
				memcpy(OutString,InString,BufferLen);

				int nLen = BufferLen - BufferLen%32 + 1;				

				char* srcStr = new char[nLen];
				char* objStr = new char[nLen];
				memset(objStr,0,nLen);

				for(int i=0 ;i<nLen;i++)
					srcStr[i] = InString != 0 ? *InString++ : 0;

				CRijndael oRijndael;
				oRijndael.MakeKey(PublicKey, CRijndael::sm_chain0, 32, 32);
				oRijndael.Encrypt(srcStr,objStr,nLen-1,iType);

				memcpy(OutString,objStr,nLen-1);

				delete[] srcStr;
				delete[] objStr;
			}
			else
			{
				//初始化OutString
				memset(OutString,0,BufferLen);

				CRijndael oRijndael;
				oRijndael.MakeKey(PublicKey, CRijndael::sm_chain0, 32, 32);
				oRijndael.Encrypt(InString,OutString,BufferLen,iType);
			}
			return true;
		}
	}
	catch(...)
	{
		return false;
	}
	//ENCODE_END 
	return false;
}

bool CEncrypt::Decrypt(char* InString, char* OutString, int BufferLen)
{
	try
	{

		//异或简单模式解密算法
		if(m_type == Encrypt_XOR256)
		{
			//初始化OutString
			memset(OutString,0,BufferLen);

			CXOR256 oXOR256(XORKey,256);			
			oXOR256.Crypt(InString,OutString,BufferLen);
			return true;
		}

		//BlowFish解密算法
		if(m_type == Encrypt_BlowFish_ECB || m_type==Encrypt_BlowFish_CBC || m_type==Encrypt_BlowFish_CFB)
		{

			//如果源字符串长度小于8，直接简单异或
			if(BufferLen<8)
			{
				memcpy(OutString,InString,BufferLen);
				char* pB = OutString;
				for (int i=0; i<BufferLen; i++)
					*pB++ ^= 0x5b;
				return true;
			}

			int iType = 0;
			if(m_type == Encrypt_BlowFish_ECB)
				iType = CBlowFish::ECB;
			else if (m_type == Encrypt_BlowFish_CBC)
				iType = CBlowFish::CBC;
			else
				iType = CBlowFish::CFB;
			
			//如果待解密字符串长度不为8的倍数
			if(BufferLen%8!=0)
			{
				//初始化OutString
				memcpy(OutString,InString,BufferLen);

				int nLen = BufferLen - BufferLen%8 + 1;				

				char* srcStr = new char[nLen];
				char* objStr = new char[nLen];
				memset(objStr,0,nLen);

				for(int i=0 ;i<nLen;i++)
					srcStr[i] = InString != 0 ? *InString++ : 0;

				CBlowFish oBlowFish((unsigned char*)PublicKey, 32);
				oBlowFish.Decrypt((unsigned char*)srcStr,(unsigned char*)objStr,nLen-1,iType);

				memcpy(OutString,objStr,nLen-1);

				delete[] srcStr;
				delete[] objStr;
			}
			else
			{
				//初始化OutString
				memset(OutString,0,BufferLen);

				CBlowFish oBlowFish((unsigned char*)PublicKey, 32);
				oBlowFish.Decrypt((unsigned char*)InString,(unsigned char*)OutString,BufferLen,iType);
			}
			return true;
		}

		//AES解密算法
		if(m_type == Encrypt_AES_ECB || m_type==Encrypt_AES_CBC || m_type==Encrypt_AES_CFB)
		{
			
			//如果源字符串长度小于32，直接简单异或
			if(BufferLen<32)
			{
				memcpy(OutString,InString,BufferLen);
				char* pB = OutString;
				for (int i=0; i<BufferLen; i++)
					*pB++ ^= 0x6a;
				return true;
			}

			int iType = 0;
			if(m_type == Encrypt_AES_ECB)
				iType = CRijndael::ECB;
			else if (m_type == Encrypt_AES_CBC)
				iType = CRijndael::CBC;
			else
				iType = CRijndael::CFB;
			
			//如果待加密字符串长度不为32的倍数
			if(BufferLen%32!=0)
			{
				memcpy(OutString,InString,BufferLen);

				int nLen = BufferLen - BufferLen%32 + 1;				

				char* srcStr = new char[nLen];
				char* objStr = new char[nLen];
				memset(objStr,0,nLen);

				for(int i=0 ;i<nLen;i++)
					srcStr[i] = InString != 0 ? *InString++ : 0;

				CRijndael oRijndael;
				oRijndael.MakeKey(PublicKey, CRijndael::sm_chain0, 32, 32);
				oRijndael.Decrypt(srcStr,objStr,nLen-1,iType);

				memcpy(OutString,objStr,nLen-1);

				delete[] srcStr;
				delete[] objStr;
			}
			else
			{
				//初始化OutString
				memset(OutString,0,BufferLen);

				CRijndael oRijndael;
				oRijndael.MakeKey(PublicKey, CRijndael::sm_chain0, 32, 32);
				oRijndael.Decrypt(InString,OutString,BufferLen,iType);
			}
			return true;
		}
	}
	catch(...)
	{
		return false;
	}
	return false;
}