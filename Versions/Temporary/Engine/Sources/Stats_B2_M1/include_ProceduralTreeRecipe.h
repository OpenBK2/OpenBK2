// Negative one is outside every tree parameter's domain and marks an omitted endpoint.
template <class T>
static T ResolveEndpoint( T endpoint, T legacyValue )
{
	return endpoint == -1 ? legacyValue : endpoint;
}

void PostLoad( bool ) override
{
	// Materialize both endpoints so an old recipe can be edited and saved as a range.
	const auto resolve = []( auto &minimum, auto &maximum, auto legacyValue )
	{
		minimum = ResolveEndpoint( minimum, legacyValue );
		maximum = ResolveEndpoint( maximum, legacyValue );
	};
	resolve( fHeightMin, fHeightMax, fHeight );
	resolve( fCrownRadiusMin, fCrownRadiusMax, fCrownRadius );
	resolve( fTrunkRadiusMin, fTrunkRadiusMax, fTrunkRadius );
	resolve( fCrownBaseMin, fCrownBaseMax, fCrownBase );
	resolve( nBranchCountMin, nBranchCountMax, nBranchCount );
	resolve( fBranchLiftMin, fBranchLiftMax, fBranchLift );
	resolve( fTrunkBendMin, fTrunkBendMax, fTrunkBend );
	resolve( fFoliageScaleMin, fFoliageScaleMax, fFoliageScale );
}
